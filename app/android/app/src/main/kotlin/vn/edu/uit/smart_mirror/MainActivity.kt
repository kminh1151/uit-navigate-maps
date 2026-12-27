package vn.edu.uit.smart_mirror

import android.annotation.SuppressLint
import android.content.Intent
import android.location.Geocoder
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.net.Uri
import android.net.wifi.WifiNetworkSpecifier
import android.os.Build
import android.os.PowerManager
import android.provider.Settings
import android.os.storage.StorageManager
import android.app.Activity
import android.os.SystemClock
import android.provider.DocumentsContract
import android.telephony.SmsManager
import io.flutter.embedding.android.FlutterActivity
import java.util.Locale
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {
    private lateinit var ch: MethodChannel
    private val sd by lazy { SdCard(this) }
    private var sdPickRes: MethodChannel.Result? = null
    private val reqSd = 4711

    /** Chạy việc chậm (đọc/ghi thẻ) ngoài luồng giao diện, trả kết quả về Dart */
    private fun bg(res: MethodChannel.Result, job: () -> Any?) = Thread {
        try { val v = job(); runOnUiThread { res.success(v) } }
        catch (e: Exception) { runOnUiThread { res.success(mapOf("ok" to false, "err" to (e.message ?: e.toString()))) } }
    }.start()

    override fun configureFlutterEngine(engine: FlutterEngine) {
        super.configureFlutterEngine(engine)
        ch = MethodChannel(engine.dartExecutor.binaryMessenger, "smartmirror/native")
        ch.setMethodCallHandler { call, res ->
            when (call.method) {
                "sdPick" -> sdPick(res)
                "sdStatus" -> bg(res) { sd.status() }
                "sdInstall" -> {
                    var last = 0L
                    bg(res) {
                        sd.install(call.argument<String>("zip")!!, call.argument<String>("local")!!) { ph, done, total ->
                            val now = SystemClock.uptimeMillis()
                            if (now - last >= 150 || done >= total) { last = now
                                runOnUiThread { ch.invokeMethod("sdProgress", mapOf("phase" to ph, "done" to done, "total" to total)) } }
                        }
                    }
                }
                "openUrl" -> { try { startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(call.argument<String>("url")!!)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) } catch (e: Exception) { }; res.success(null) }
                "keepScreenOn" -> {
                    if (call.argument<Boolean>("on") == true) window.addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    else window.clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    res.success(null)
                }
                "sdDestList" -> bg(res) { sd.destList(call.argument<String>("id")!!) }
                "sdCopyMapOut", "sdDestWrite" -> {
                    var last = 0L
                    val prog: (Int, Long, Long) -> Unit = { ph, done, total ->
                        val now = SystemClock.uptimeMillis()
                        if (now - last >= 150 || done >= total) { last = now
                            runOnUiThread { ch.invokeMethod("sdProgress", mapOf("phase" to ph, "done" to done, "total" to total)) } }
                    }
                    bg(res) {
                        if (call.method == "sdCopyMapOut") sd.copyMapOut(call.argument<String>("id")!!, call.argument<String>("out")!!, prog)
                        else sd.destWrite(call.argument<String>("id")!!, call.argument<String>("list")!!, call.argument<Map<String, String>>("files")!!, prog)
                    }
                }
                "sdRemove" -> bg(res) { sd.remove(call.argument<String>("id")!!) }
                "sdSetActive" -> bg(res) { sd.setActive(call.argument<String>("id")!!) }
                "sendSms" -> res.success(sendSms(call.argument<String>("phone")!!, call.argument<String>("text")!!))
                "address" -> Thread {   // Geocoder chạy mạng -> không chặn luồng giao diện
                    val a = address(call.argument<Double>("lat")!!, call.argument<Double>("lng")!!)
                    runOnUiThread { res.success(a) }
                }.start()
                "call" -> { callPhone(call.argument<String>("phone")!!); res.success(null) }
                "wifiJoin" -> wifiJoin(call.argument<String>("ssid")!!, call.argument<String>("pass")!!, res)
                "wifiLeave" -> { wifiLeave(); res.success(null) }
                "batteryExemption" -> { askBattery(); res.success(null) }
                "netInfo" -> res.success(netInfo())
                else -> res.notImplemented()
            }
        }
    }

    /** Mở hộp chọn thư mục của Android. Có thẻ nhớ đang cắm (khe thẻ / OTG) thì mở thẳng vào thẻ đó:
     *  người dùng chỉ cần bấm "Dùng thư mục này" rồi "Cho phép". */
    private fun sdPick(res: MethodChannel.Result) {
        sdPickRes?.success(mapOf("ok" to false, "err" to "cancel"))
        sdPickRes = res
        // Android 11+ KHÔNG cho chọn thư mục gốc của thẻ SD ("Can't use this folder") -> mở sẵn thư mục maps/
        // (màn hình xe tự tạo thư mục này khi khởi động), người dùng chỉ bấm "Sử dụng thư mục này" + "Cho phép".
        // Đầu đọc USB OTG thì chọn gốc cũng được (app tự tìm / tạo maps/ bên trong).
        val vol = getSystemService(StorageManager::class.java).storageVolumes.firstOrNull { it.isRemovable && it.state == "mounted" }
        var i: Intent = if (Build.VERSION.SDK_INT >= 29 && vol != null) vol.createOpenDocumentTreeIntent() else Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
        val uuid = vol?.uuid
        if (Build.VERSION.SDK_INT >= 26 && uuid != null)
            i.putExtra(DocumentsContract.EXTRA_INITIAL_URI, DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "$uuid:maps"))
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION or
                Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION or Intent.FLAG_GRANT_PREFIX_URI_PERMISSION)
        try { startActivityForResult(i, reqSd) }
        catch (e: Exception) { sdPickRes = null; res.success(mapOf("ok" to false, "err" to "nopicker")) }
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        if (requestCode != reqSd) { super.onActivityResult(requestCode, resultCode, data); return }
        val res = sdPickRes ?: return
        sdPickRes = null
        val uri = data?.data
        if (resultCode != Activity.RESULT_OK || uri == null) { res.success(mapOf("ok" to false, "err" to "cancel")); return }
        bg(res) { sd.accept(uri) }
    }

    /** Mạng MẶC ĐỊNH của máy (không phải Wi-Fi riêng của màn hình mà app đang gắn vào): có Internet? là Wi-Fi? */
    private fun netInfo(): Map<String, Boolean> {
        val cm = getSystemService(CONNECTIVITY_SERVICE) as ConnectivityManager
        if (Build.VERSION.SDK_INT < 23) {
            @Suppress("DEPRECATION") val ni = cm.activeNetworkInfo
            @Suppress("DEPRECATION") return mapOf("internet" to (ni?.isConnected == true), "wifi" to (ni?.type == ConnectivityManager.TYPE_WIFI))
        }
        val caps = cm.getNetworkCapabilities(cm.activeNetwork) ?: return mapOf("internet" to false, "wifi" to false)
        val internet = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET) &&
                caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)
        val wifi = caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) || caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)
        return mapOf("internet" to internet, "wifi" to wifi)
    }

    /** Tiếng Việt có dấu -> mã hóa UCS-2 (70 ký tự/phần) -> chia nhiều phần và ghép lại ở máy nhận. */
    private fun sendSms(phone: String, text: String): Boolean = try {
        val sms = if (Build.VERSION.SDK_INT >= 31) getSystemService(SmsManager::class.java) else @Suppress("DEPRECATION") SmsManager.getDefault()
        val parts = sms.divideMessage(text)
        if (parts.size > 1) sms.sendMultipartTextMessage(phone, null, parts, null, null) else sms.sendTextMessage(phone, null, text, null, null)
        true
    } catch (e: Exception) { false }

    @Suppress("DEPRECATION")
    private fun address(lat: Double, lng: Double): String? = try {
        if (!Geocoder.isPresent()) null
        else Geocoder(this, Locale("vi", "VN")).getFromLocation(lat, lng, 1)?.firstOrNull()?.let { a ->
            (0..a.maxAddressLineIndex).joinToString(", ") { a.getAddressLine(it) }
        }
    } catch (e: Exception) { null }

    @SuppressLint("MissingPermission")
    private fun callPhone(phone: String) {
        startActivity(Intent(Intent.ACTION_CALL, Uri.parse("tel:$phone")).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    // ---- Wi-Fi rieng cua man hinh (chep ban do). Android 10+: he thong hoi nguoi dung 1 lan roi tu noi.
    // bindProcessToNetwork: MOI ket noi cua app (ca HTTP cua Dart) di qua Wi-Fi nay du no khong co Internet.
    private var wifiCb: ConnectivityManager.NetworkCallback? = null

    private fun wifiJoin(ssid: String, pass: String, res: MethodChannel.Result) {
        if (Build.VERSION.SDK_INT < 29) { res.success(false); return }   // Android 9-: nguoi dung tu vao Wi-Fi trong Cai dat
        wifiLeave()
        val cm = getSystemService(ConnectivityManager::class.java)
        val spec = WifiNetworkSpecifier.Builder().setSsid(ssid).setWpa2Passphrase(pass).build()
        val req = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).setNetworkSpecifier(spec).build()
        var answered = false
        val cb = object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(n: Network) { cm.bindProcessToNetwork(n); runOnUiThread { if (!answered) { answered = true; res.success(true) } } }
            override fun onUnavailable() { runOnUiThread { if (!answered) { answered = true; res.success(false) } } }
            override fun onLost(n: Network) { cm.bindProcessToNetwork(null) }
        }
        wifiCb = cb
        cm.requestNetwork(req, cb, 60000)
    }

    private fun wifiLeave() {
        val cm = getSystemService(ConnectivityManager::class.java)
        cm.bindProcessToNetwork(null)
        wifiCb?.let { try { cm.unregisterNetworkCallback(it) } catch (e: Exception) { } }
        wifiCb = null
    }

    @SuppressLint("BatteryLife")
    private fun askBattery() {
        val pm = getSystemService(PowerManager::class.java)
        if (!pm.isIgnoringBatteryOptimizations(packageName))
            startActivity(Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName")))
    }
}
