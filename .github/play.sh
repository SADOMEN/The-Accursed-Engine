# Made by AI
# Packs a sample game, and plays it in a window with real key presses. linux.sh starts this.
build/engine/launcher/accursed --pack games/village packed || exit 1
packed/Village &
game=$!
sleep 8
import -window root made/pictures/window-menu.png
window="$(xdotool search --name '^Village$' | head -1)"
xdotool windowfocus "$window"
sleep 1
xdotool key Return
sleep 5
import -window root made/pictures/window-playing.png
xdotool keydown d
sleep 2
xdotool keyup d
sleep 1
import -window root made/pictures/window-walked.png
kill -0 $game || { echo "The game ended by itself"; exit 1; }
kill $game
cmp -s made/pictures/window-playing.png made/pictures/window-walked.png && { echo "A key press changed nothing"; exit 1; }
exit 0
