# In ra cong COM cua node 2 (chip CH343, VID 1A86) hoac node 1 (USB cua ESP32-C3, VID 303A)
import sys
from serial.tools import list_ports
want = 0x1A86 if sys.argv[1] == 'node2' else 0x303A
for p in list_ports.comports():
    if p.vid == want: print(p.device); break
else: print('NONE')
