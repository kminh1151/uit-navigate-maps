package vn.edu.uit.smart_mirror

// Thẻ nhớ của màn hình xe, cắm vào điện thoại (khe thẻ hoặc đầu đọc thẻ OTG).
// Dùng Storage Access Framework: người dùng chọn thẻ 1 lần, app giữ quyền đọc/ghi lâu dài (takePersistableUriPermission)
// -> lần sau cắm lại đúng thẻ đó (cùng đầu đọc) là app tự thấy, không phải chọn lại. Không cần quyền bộ nhớ nào.
//
// Bố cục trên thẻ (giống firmware/lib/nav/map_store.cpp):  maps/active.txt  +  maps/<mã vùng>/manifest.json + *.bin
// Khi chép: ghi các file .bin trước, kiểm CRC-32 bằng cách ĐỌC LẠI TỪ THẺ, ghi manifest.json SAU CÙNG
// -> rút thẻ giữa chừng thì thư mục thiếu manifest, màn hình bỏ qua (không dùng nhầm bản đồ hỏng).

import android.content.ContentResolver
import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import android.provider.DocumentsContract.Root
import org.json.JSONObject
import java.io.File
import java.util.zip.CRC32
import java.util.zip.ZipFile

class SdCard(private val ctx: Context) {
    private val cr: ContentResolver = ctx.contentResolver
    private val prefs = ctx.getSharedPreferences("sdcard", Context.MODE_PRIVATE)
    private val idRe = Regex("^[a-z0-9_-]{1,6}$")
    private val fileRe = Regex("^[a-z0-9._]+$")

    class Err(msg: String) : Exception(msg)
    private data class Doc(val id: String, val name: String, val mime: String, val size: Long) {
        val isDir get() = mime == Document.MIME_TYPE_DIR
    }

    var tree: Uri?
        get() = prefs.getString("tree", null)?.let { Uri.parse(it) }
        set(v) { prefs.edit().putString("tree", v?.toString()).apply() }

    /** Người dùng vừa chọn 1 thư mục: kiểm có phải thẻ nhớ không, giữ quyền lâu dài */
    fun accept(uri: Uri): Map<String, Any?> {
        val docId = DocumentsContract.getTreeDocumentId(uri)
        if (docId.startsWith("primary")) return mapOf("ok" to false, "err" to "primary")   // bộ nhớ trong của điện thoại
        val path = docId.substringAfter(':', "")
        if (path.isNotEmpty() && path != "maps") return mapOf("ok" to false, "err" to "notmaps")   // chọn nhầm thư mục khác trên thẻ
        val flags = android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION or android.content.Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        cr.takePersistableUriPermission(uri, flags)
        // bỏ quyền thẻ cũ (đổi thẻ / đổi đầu đọc) cho gọn
        for (p in cr.persistedUriPermissions) if (p.uri != uri) try { cr.releasePersistableUriPermission(p.uri, flags) } catch (_: Exception) {}
        tree = uri
        return status()
    }

    private fun docUri(t: Uri, id: String) = DocumentsContract.buildDocumentUriUsingTree(t, id)

    private fun children(t: Uri, parent: String): List<Doc> {
        val out = ArrayList<Doc>()
        val q = DocumentsContract.buildChildDocumentsUriUsingTree(t, parent)
        cr.query(q, arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE), null, null, null)?.use { c ->
            while (c.moveToNext()) out.add(Doc(c.getString(0), c.getString(1) ?: "", c.getString(2) ?: "", if (c.isNull(3)) 0 else c.getLong(3)))
        } ?: throw Err("absent")
        return out
    }

    private fun child(t: Uri, parent: String, name: String) = children(t, parent).firstOrNull { it.name == name }

    private fun mkdir(t: Uri, parent: String, name: String): String {
        child(t, parent, name)?.let { if (it.isDir) return it.id else delete(t, it.id) }
        val u = DocumentsContract.createDocument(cr, docUri(t, parent), Document.MIME_TYPE_DIR, name) ?: throw Err("Không tạo được thư mục $name trên thẻ")
        return DocumentsContract.getDocumentId(u)
    }

    /** Tạo file mới (xóa file trùng tên trước, không thì hệ thống đặt "tên (1)") */
    private fun newFile(t: Uri, parent: String, name: String): Uri {
        child(t, parent, name)?.let { delete(t, it.id) }
        return DocumentsContract.createDocument(cr, docUri(t, parent), "application/octet-stream", name) ?: throw Err("Không ghi được $name lên thẻ")
    }

    private fun delete(t: Uri, id: String) { DocumentsContract.deleteDocument(cr, docUri(t, id)) }

    private fun readText(t: Uri, id: String): String = cr.openInputStream(docUri(t, id))?.use { it.readBytes().toString(Charsets.UTF_8) } ?: ""

    private fun writeText(t: Uri, parent: String, name: String, s: String) {
        val u = newFile(t, parent, name)
        (cr.openOutputStream(u, "w") ?: throw Err("Không ghi được $name")).use { it.write(s.toByteArray(Charsets.UTF_8)) }
    }

    /** Thư mục maps/ trên thẻ (tạo nếu create = true). Người dùng chọn đúng thư mục "maps" thì dùng luôn. */
    private fun mapsDir(t: Uri, create: Boolean): String? {
        val root = DocumentsContract.getTreeDocumentId(t)
        val rootName = root.substringAfterLast('/').substringAfter(':')
        if (rootName == "maps") return root
        return child(t, root, "maps")?.takeIf { it.isDir }?.id ?: if (create) mkdir(t, root, "maps") else null
    }

    /** Tên thẻ + dung lượng trống, lấy từ "root" của nhà cung cấp tài liệu */
    private fun rootInfo(t: Uri): Triple<String, Long, Long> {
        val rootId = DocumentsContract.getTreeDocumentId(t).substringBefore(':')
        var title = "Thẻ nhớ"; var free = -1L; var cap = -1L
        try {
            cr.query(DocumentsContract.buildRootsUri(t.authority!!), null, null, null, null)?.use { c ->
                val iId = c.getColumnIndex(Root.COLUMN_ROOT_ID); val iT = c.getColumnIndex(Root.COLUMN_TITLE)
                val iF = c.getColumnIndex(Root.COLUMN_AVAILABLE_BYTES); val iC = c.getColumnIndex("capacity_bytes")
                while (c.moveToNext()) if (iId >= 0 && c.getString(iId) == rootId) {
                    if (iT >= 0) title = c.getString(iT) ?: title
                    if (iF >= 0 && !c.isNull(iF)) free = c.getLong(iF)
                    if (iC >= 0 && !c.isNull(iC)) cap = c.getLong(iC)
                }
            }
        } catch (_: Exception) {}
        // nhiều máy không cho app đọc danh sách "root" -> hỏi thẳng StorageManager + StatFs theo mã thẻ (vd 82F3-1614)
        if (free < 0 || title == "Thẻ nhớ") try {
            val sm = ctx.getSystemService(android.os.storage.StorageManager::class.java)
            val vol = sm.storageVolumes.firstOrNull { it.uuid == rootId }
            if (vol != null) {
                title = vol.getDescription(ctx) ?: title
                val dir = if (android.os.Build.VERSION.SDK_INT >= 30) vol.directory else File("/storage/$rootId")
                if (dir != null && free < 0) { val st = android.os.StatFs(dir.path); free = st.availableBytes; cap = st.totalBytes }
            }
        } catch (_: Exception) {}
        return Triple(title, free, cap)
    }

    /** Trạng thái thẻ: có cắm không, tên, dung lượng, các bản đồ trên thẻ */
    fun status(): Map<String, Any?> {
        val t = tree ?: return mapOf("ok" to false, "err" to "none")
        if (cr.persistedUriPermissions.none { it.uri == t && it.isWritePermission }) return mapOf("ok" to false, "err" to "none")
        return try {
            val (title, free, cap) = rootInfo(t)
            val md = mapsDir(t, false)
            val maps = ArrayList<Map<String, Any?>>()
            var active = ""
            if (md != null) {
                val kids = children(t, md)
                kids.firstOrNull { it.name == "active.txt" }?.let { active = readText(t, it.id).trim() }
                for (d in kids) {
                    if (!d.isDir) continue
                    val files = children(t, d.id)
                    val man = files.firstOrNull { it.name == "manifest.json" } ?: continue   // chép dở: bỏ qua
                    val raw = readText(t, man.id)
                    var complete = true; var bytes = 0L
                    try {
                        val arr = JSONObject(raw).getJSONArray("files")
                        for (i in 0 until arr.length()) {
                            val f = arr.getJSONObject(i); val sz = f.getLong("size"); bytes += sz
                            if (files.firstOrNull { it.name == f.getString("name") }?.size != sz) complete = false
                        }
                    } catch (_: Exception) { complete = false }
                    maps.add(mapOf("dir" to d.name, "manifest" to raw, "bytes" to bytes, "complete" to complete))
                }
            }
            mapOf("ok" to true, "name" to title, "free" to free, "cap" to cap, "active" to active, "maps" to maps)
        } catch (e: Exception) {
            mapOf("ok" to false, "err" to "absent")   // thẻ đã rút / đầu đọc đã tháo
        }
    }

    /**
     * Chép 1 gói .zip vào thẻ: maps/<id>/ . Đồng thời giữ manifest.json + search.bin trong máy (localDir)
     * để tab "Đi đâu" tìm địa điểm không cần mạng, không cần cắm thẻ.
     * progress(phase, done, total): phase 0 = chép, 1 = kiểm tra lại trên thẻ.
     */
    fun install(zipPath: String, localDir: String, progress: (Int, Long, Long) -> Unit): Map<String, Any?> {
        val t = tree ?: throw Err("Chưa chọn thẻ nhớ")
        ZipFile(zipPath).use { zip ->
            val manEntry = zip.getEntry("manifest.json") ?: throw Err("File tải về không phải gói bản đồ")
            val raw = zip.getInputStream(manEntry).use { it.readBytes().toString(Charsets.UTF_8) }
            val man = JSONObject(raw)
            val id = man.getString("id")
            if (!idRe.matches(id)) throw Err("Mã vùng lạ: $id")
            val arr = man.getJSONArray("files")
            val files = (0 until arr.length()).map { arr.getJSONObject(it) }
            for (f in files) if (!fileRe.matches(f.getString("name"))) throw Err("Tên file lạ trong gói")
            val total = files.sumOf { it.getLong("size") }

            val (_, free, _) = rootInfo(t)
            val md = mapsDir(t, true)!!
            val old = child(t, md, id)
            if (free >= 0 && free + (old?.let { dirBytes(t, it.id) } ?: 0L) < total + 4_000_000L)
                throw Err("Thẻ nhớ không đủ chỗ: cần ${total / 1_000_000 + 4} MB, còn trống ${free / 1_000_000} MB. Hãy xóa bớt bản đồ cũ.")
            if (old != null) delete(t, old.id)          // cập nhật: xóa bản cũ trước
            child(t, md, "$id.part")?.let { delete(t, it.id) }
            val dir = mkdir(t, md, id)
            try {
                // 1. chép các file .bin
                var done = 0L
                val buf = ByteArray(256 * 1024)
                val written = HashMap<String, Uri>()
                for (f in files) {
                    val name = f.getString("name")
                    val e = zip.getEntry(name) ?: throw Err("Gói thiếu file $name")
                    val u = newFile(t, dir, name); written[name] = u
                    zip.getInputStream(e).use { inp ->
                        (cr.openOutputStream(u, "w") ?: throw Err("Không ghi được $name")).use { out ->
                            while (true) { val n = inp.read(buf); if (n < 0) break; out.write(buf, 0, n); done += n; progress(0, done, total) }
                        }
                    }
                }
                // 2. đọc lại từ thẻ, kiểm kích thước + CRC-32 (thẻ rẻ / tiếp xúc lỏng hay ghi sai)
                done = 0L
                for (f in files) {
                    val name = f.getString("name"); val crc = CRC32(); var n0 = 0L
                    (cr.openInputStream(written[name]!!) ?: throw Err("Không đọc lại được $name")).use { inp ->
                        while (true) { val n = inp.read(buf); if (n < 0) break; crc.update(buf, 0, n); n0 += n; done += n; progress(1, done, total) }
                    }
                    if (n0 != f.getLong("size") || crc.value != f.getLong("crc32"))
                        throw Err("Thẻ ghi sai file $name. Thử cắm lại thẻ cho chặt rồi làm lại.")
                }
                // 3. manifest SAU CÙNG -> màn hình mới coi là bản đồ dùng được
                writeText(t, dir, "manifest.json", raw)
            } catch (e: Exception) {
                try { delete(t, dir) } catch (_: Exception) {}
                throw e
            }
            // 4. chưa có bản đồ đang dùng (hoặc bản đang dùng đã mất) -> dùng bản mới. Có rồi thì giữ:
            //    màn hình tự đổi sang bản đồ chứa vị trí xe / điểm đến.
            val kids = children(t, md)
            val act = kids.firstOrNull { it.name == "active.txt" }?.let { readText(t, it.id).trim() } ?: ""
            if (act.isEmpty() || kids.none { it.isDir && it.name == act }) writeText(t, md, "active.txt", id)
            // 5. bản nhỏ trong máy cho tìm kiếm offline
            try {
                val ld = File(localDir, id); ld.deleteRecursively(); ld.mkdirs()
                File(ld, "manifest.json").writeText(raw)
                zip.getEntry("search.bin")?.let { e -> zip.getInputStream(e).use { i -> File(ld, "search.bin").outputStream().use { i.copyTo(it) } } }
                File(ld, ".lite").writeText("1"); File(ld, ".ok").writeText("ok")
            } catch (_: Exception) {}
            return mapOf("ok" to true, "id" to id)
        }
    }

    private fun dirBytes(t: Uri, id: String): Long = try { children(t, id).sumOf { it.size } } catch (_: Exception) { 0L }

    /** Xóa 1 bản đồ khỏi thẻ. Nếu đó là bản đang dùng thì chuyển sang bản còn lại (hoặc bỏ trống). */
    fun remove(dirName: String): Map<String, Any?> {
        val t = tree ?: throw Err("Chưa chọn thẻ nhớ")
        val md = mapsDir(t, false) ?: return status()
        child(t, md, dirName)?.let { delete(t, it.id) }
        val kids = children(t, md)
        val act = kids.firstOrNull { it.name == "active.txt" }
        if (act != null && readText(t, act.id).trim() == dirName) {
            val next = kids.firstOrNull { it.isDir && idRe.matches(it.name) }
            if (next != null) writeText(t, md, "active.txt", next.name) else delete(t, act.id)
        }
        return status()
    }

    fun setActive(id: String): Map<String, Any?> {
        val t = tree ?: throw Err("Chưa chọn thẻ nhớ")
        writeText(t, mapsDir(t, true)!!, "active.txt", id)
        return status()
    }

    // ------------------------------------------------------------ điểm đến đã lưu (bảng chỉ đường) trên thẻ
    // maps/<vùng>/dest/list.txt (mỗi dòng: số ô<TAB>vĩ độ e7<TAB>kinh độ e7<TAB>tên) + 01.tbl .. 10.tbl

    private val needFiles = listOf("seg.bin", "geom.bin", "junc.bin", "names.bin", "grid.bin", "chnode.bin", "ch.bin", "conds.bin", "cc.bin")

    /** Danh sách điểm đến đang có trên thẻ của 1 bản đồ: list.txt + kích thước từng NN.tbl */
    fun destList(dirName: String): Map<String, Any?> {
        val t = tree ?: throw Err("Chưa chọn thẻ nhớ")
        val md = mapsDir(t, false) ?: return mapOf("ok" to true, "list" to "", "tbl" to mapOf<String, Long>())
        val d = child(t, md, dirName)?.takeIf { it.isDir } ?: throw Err("Thẻ không có bản đồ $dirName")
        val dd = child(t, d.id, "dest")?.takeIf { it.isDir } ?: return mapOf("ok" to true, "list" to "", "tbl" to mapOf<String, Long>())
        val kids = children(t, dd.id)
        val list = kids.firstOrNull { it.name == "list.txt" }?.let { readText(t, it.id) } ?: ""
        val tbl = HashMap<String, Long>()
        for (k in kids) if (k.name.endsWith(".tbl")) tbl[k.name] = k.size
        return mapOf("ok" to true, "list" to list, "tbl" to tbl)
    }

    /** Chép các file bản đồ cần để tính bảng chỉ đường từ thẻ về máy (outDir). progress(2, done, total) */
    fun copyMapOut(dirName: String, outDir: String, progress: (Int, Long, Long) -> Unit): Map<String, Any?> {
        val t = tree ?: throw Err("Chưa chọn thẻ nhớ")
        val md = mapsDir(t, false) ?: throw Err("Thẻ chưa có bản đồ")
        val d = child(t, md, dirName)?.takeIf { it.isDir } ?: throw Err("Thẻ không có bản đồ $dirName")
        val kids = children(t, d.id)
        val files = needFiles.mapNotNull { n -> kids.firstOrNull { it.name == n } }
        for (n in needFiles) if (n != "cc.bin" && files.none { it.name == n }) throw Err("Bản đồ trên thẻ thiếu file $n. Hãy cập nhật lại bản đồ.")
        val total = files.sumOf { it.size }
        val out = File(outDir); out.deleteRecursively(); out.mkdirs()
        var done = 0L
        val buf = ByteArray(256 * 1024)
        for (f in files) {
            (cr.openInputStream(docUri(t, f.id)) ?: throw Err("Không đọc được ${f.name} trên thẻ")).use { inp ->
                File(out, f.name).outputStream().use { o ->
                    while (true) { val n = inp.read(buf); if (n < 0) break; o.write(buf, 0, n); done += n; progress(2, done, total) }
                }
            }
            if (File(out, f.name).length() != f.size) throw Err("Đọc thẻ bị lỗi (${f.name}). Cắm lại thẻ cho chặt rồi thử lại.")
        }
        return mapOf("ok" to true, "bytes" to total)
    }

    /**
     * Ghi điểm đến lên thẻ: các bảng mới (slot -> file trong máy) ghi trước + đọc lại kiểm CRC,
     * xóa bảng của ô không còn dùng, list.txt ghi SAU CÙNG. progress(3, done, total)
     */
    fun destWrite(dirName: String, list: String, files: Map<String, String>, progress: (Int, Long, Long) -> Unit): Map<String, Any?> {
        val t = tree ?: throw Err("Chưa chọn thẻ nhớ")
        val md = mapsDir(t, false) ?: throw Err("Thẻ chưa có bản đồ")
        val d = child(t, md, dirName)?.takeIf { it.isDir } ?: throw Err("Thẻ không có bản đồ $dirName")
        val dd = mkdir(t, d.id, "dest")
        val total = files.values.sumOf { File(it).length() }
        val (_, free, _) = rootInfo(t)
        if (free >= 0 && free < total + 1_000_000L) throw Err("Thẻ nhớ không đủ chỗ: cần ${total / 1_000_000 + 1} MB")
        var done = 0L
        val buf = ByteArray(256 * 1024)
        for ((name, path) in files) {
            if (!Regex("^(0[1-9]|10)\\.tbl$").matches(name)) throw Err("Tên bảng lạ: $name")
            val src = File(path); val crc = CRC32()
            val u = newFile(t, dd, name)
            src.inputStream().use { inp ->
                (cr.openOutputStream(u, "w") ?: throw Err("Không ghi được $name")).use { o ->
                    while (true) { val n = inp.read(buf); if (n < 0) break; o.write(buf, 0, n); crc.update(buf, 0, n); done += n; progress(3, done, total) }
                }
            }
            val c2 = CRC32(); var n0 = 0L
            (cr.openInputStream(u) ?: throw Err("Không đọc lại được $name")).use { inp ->
                while (true) { val n = inp.read(buf); if (n < 0) break; c2.update(buf, 0, n); n0 += n }
            }
            if (n0 != src.length() || c2.value != crc.value) throw Err("Thẻ ghi sai $name. Cắm lại thẻ cho chặt rồi thử lại.")
        }
        // ô không còn trong danh sách -> xóa bảng cũ
        val keep = list.lines().mapNotNull { it.substringBefore('\t').trim().toIntOrNull() }.map { String.format(java.util.Locale.ROOT, "%02d.tbl", it) }.toSet()
        for (k in children(t, dd)) if (k.name.endsWith(".tbl") && k.name !in keep) try { delete(t, k.id) } catch (_: Exception) {}
        if (list.isBlank()) child(t, dd, "list.txt")?.let { delete(t, it.id) } else writeText(t, dd, "list.txt", list)
        return mapOf("ok" to true)
    }
}
