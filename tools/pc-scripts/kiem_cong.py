# Liet ke cong COM (ESP32) -> kiem-cong.txt
import os
from serial.tools import list_ports
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'kiem-cong.txt')
with open(out, 'w', encoding='utf-8') as f:
    for p in list_ports.comports():
        f.write('%s | %s | vid=%s pid=%s | %s\n' % (p.device, p.description, hex(p.vid) if p.vid else '-', hex(p.pid) if p.pid else '-', p.hwid))
print(open(out, encoding='utf-8').read())
