# Made by AI
# Builds and tests on Linux. The first mistakes are shown on the page of the run, also to those who are not signed in.
report() { # a title, and then the text
    local text="${2//'%'/%25}"
    text="${text//$'\r'/}"
    echo "::error title=$1::${text//$'\n'/%0A}"
}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER_LAUNCHER=ccache > setup.log 2>&1 || { cat setup.log; report "Setting up" "$(tail -c 3500 setup.log)"; exit 1; }
if ! cmake --build build -- -k 0 > build.log 2>&1; then
    cat build.log
    grep -E "error|undefined reference" build.log | sort -u > mistakes.log
    for i in 1 2 3 4 5 6 7 8; do
        part="$(tail -n +$(((i - 1) * 18 + 1)) mistakes.log | head -18 | cut -c1-330)"
        [ -n "$part" ] && report "Building $i ($(wc -l < mistakes.log) mistakes)" "$part"
    done
    exit 1
fi
xvfb-run -a ctest --test-dir build --output-on-failure -j 2 > tests.log 2>&1
worked=$?
cat tests.log
echo "::notice title=Tests::$(grep 'tests passed' tests.log)"
mkdir -p made/pictures
for game in block-worlds village first-game; do
    xvfb-run -a -s '-screen 0 1920x1080x24' build/engine/launcher/accursed --picture games/$game made/pictures/$game.png 1 > picture.log 2>&1 || report "A picture of $game" "$(tail -c 2000 picture.log)"
done
xvfb-run -a -s '-screen 0 1280x720x24' bash .github/play.sh > play.log 2>&1 || { worked=1; report "Playing a packed game" "$(tail -c 2000 play.log)"; }
cp tests.log made/
[ $worked = 0 ] && cp build/engine/launcher/accursed made/ && strip made/accursed
grep -q '^100% tests passed' tests.log || report "Tests" "$(grep -vE '^pass|Passed|Start |^ *$' tests.log | head -c 3500)"
exit $worked
