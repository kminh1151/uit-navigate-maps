#!/bin/bash
# Chay toan bo kiem thu v6 tren may tinh. Can goi ban do TP.HCM (thu muc da giai nen): python3 tools/mapgen/build_region.py hcm, roi: bash sim/run_tests.sh <thu_muc_goi>
set -e
cd "$(dirname "$0")/.."
PKG=${1:-osm/pkg_hcm}
F=firmware/lib
g++ -O2 -std=c++17 -I$F/core -I$F/nav sim/test_core.cpp $F/core/{can_proto,sensor_node,fall_detector,sos_controller,protocol,util,nmea}.cpp $F/nav/map_store.cpp -o /tmp/test_core
/tmp/test_core
g++ -O2 -std=c++17 -I$F/core -I$F/nav -I$F/ui -I$F/app sim/v6/cosim_v6.cpp $F/core/{can_proto,sensor_node,fall_detector,sos_controller,protocol,util,nmea}.cpp $F/nav/{smap,router,navigator,table,map_store}.cpp $F/ui/{gfx,screen}.cpp $F/app/node2_app.cpp -o /tmp/cosim_v6
/tmp/cosim_v6 "$PKG" sim/v6/shots
g++ -O2 -std=c++17 -I$F/nav -Isim/nav sim/nav/navsim.cpp $F/nav/{smap,router,navigator,table}.cpp -o /tmp/navsim
/tmp/navsim "$PKG" 120 sim/nav/navsim_result.json | tail -8
python3 sim/nav/summ.py sim/nav/navsim_result.json
