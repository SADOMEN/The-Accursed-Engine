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
sleep 2
xdotool key Down Down Down Return # makes a new world
sleep 6
import -window root made/pictures/window-playing.png
xdotool keydown w
sleep 2
xdotool keyup w
sleep 1
import -window root made/pictures/window-walked.png
kill -0 $game || { echo "The game ended by itself"; exit 1; }
kill $game
cmp -s made/pictures/window-playing.png made/pictures/window-walked.png && { echo "A key press changed nothing"; exit 1; }
exit 0
