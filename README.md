sudo apt install cmake ninja-build g++ git    # if missing; needs CMake ≥ 3.22
unzip academy-reports-m0.zip && cd academy-reports

cmake --preset linux-debug                    # first run downloads Catch2 (~1 min)
cmake --build --preset linux-debug -j
ctest --preset linux-debug                    # expect: 100% tests passed
./build/linux-debug/bin/academy --version     # academy 0.1.0

cmake --preset linux-sanitize                    # first run downloads Catch2 (~1 min)
cmake --build --preset linux-sanitize -j
ctest --preset linux-sanitize                    # expect: 100% tests passed
./build/linux-sanitize/bin/academy --version     # academy 0.1.0

cd academy-reports
mkdir -p third_party/sqlite && cd third_party/sqlite
curl -LO <https://www.sqlite.org/2024/sqlite-amalgamation-3460000.zip>
unzip sqlite-amalgamation-*.zip && mv sqlite-amalgamation-*/sqlite3.{c,h} . && rm -rf sqlite-amalgamation-*
