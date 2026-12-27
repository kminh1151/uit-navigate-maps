# Doc log khoi dong cua ESP32 trong 20 giay, ghi ra xem-log-node2.txt (cung thu muc)
import sys, time, os
import serial
from serial.tools import list_ports
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'xem-log-dangchay.txt')
ports = [p for p in list_ports.comports() if p.vid in (0x1A86, 0x303A, 0x10C4, 0x0403)]
ports.sort(key=lambda p: 0 if p.vid == 0x1A86 else 1)
with open(out, 'w', encoding='utf-8') as f:
    if not ports:
        f.write('KHONG THAY ESP32. Cac cong: %s\n' % [(p.device, p.description) for p in list_ports.comports()]); print('Khong thay ESP32'); sys.exit(1)
    p = ports[0]; f.write('Cong: %s %s\n' % (p.device, p.description)); print('Cong', p.device)
    s = serial.Serial(); s.port = p.device; s.baudrate = 115200; s.timeout = 0.2
    s.dtr = False; s.rts = False; s.open()   # KHONG reset chip: xem trang thai dang chay
    t0 = time.time()
    while time.time() - t0 < (float(sys.argv[1]) if len(sys.argv) > 1 else 20):
        d = s.read(4096)
        if d:
            txt = d.decode('utf-8', 'replace'); f.write(txt); f.flush(); print(txt, end='')
    s.close()
print('\n== XONG, da ghi xem-log-node2.txt ==')
