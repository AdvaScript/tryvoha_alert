# Notices

- Based on the CardputerZero Template (c) M5Stack Technology CO LTD, MIT license (see LICENSE).
- Alert data: Tryvoha.online API (https://tryvoha.online/api). Unofficial; do not rely on it for safety decisions.
- Map: Natural Earth admin-1 boundaries (public domain), converted by tools/gen_map.py.
- Regenerate map: python3 tools/gen_map.py ne_10m_admin_1_states_provinces.geojson
- Regenerate icons: python3 tools/gen_icons.py
- Parser tests: g++ -std=c++17 -Isrc/tryvoha tests/parse_test.cpp src/tryvoha/json.cpp src/tryvoha/data_service.cpp src/tryvoha/http.cpp -DTRYVOHA_HAVE_LIBCURL=1 -lcurl -lpthread
- Desktop preview: TRYVOHA_PREVIEW=1 TRYVOHA_PAGE=main|list|settings|about|language TRYVOHA_REGION=<slug> TRYVOHA_SHOT=60
