#!/bin/sh
# Builds and runs the tests of the app's plain logic (test/*_test.cpp), on the computer
set -e
cd "$(dirname "$0")/.."
mkdir -p build
c++ -std=gnu++17 -Wall -I lib/fm1core/src -o build/midimap_test test/midimap_test.cpp lib/fm1core/src/midimap.cpp
build/midimap_test
c++ -std=gnu++17 -Wall -I lib/fm1core/src -o build/sloopfmt_test test/sloopfmt_test.cpp lib/fm1core/src/sloopfmt.cpp
build/sloopfmt_test
c++ -std=gnu++17 -Wall -I lib/fm1core/src -o build/mirror_test test/mirror_test.cpp lib/fm1core/src/mirror.cpp
build/mirror_test
c++ -std=gnu++17 -Wall -I lib/fm1core/src -o build/shrubfmt_test test/shrubfmt_test.cpp lib/fm1core/src/shrubfmt.cpp lib/fm1core/src/sloopfmt.cpp
build/shrubfmt_test
c++ -std=gnu++17 -Wall -I lib/fm1core/src -o build/infektfmt_test test/infektfmt_test.cpp lib/fm1core/src/infektfmt.cpp
build/infektfmt_test
