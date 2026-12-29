#!/bin/bash
# simulator.sh <Biblioglot.app> <folder>: starts the app on a pretend iPad, opens its screens one after the other and takes a
# picture of each. Fails when one of them ends the app.
set -u
app=$1 out=$2
id=org.cincottash.biblioglot
pad=$(xcrun simctl list devices available | grep -E "iPad Air 11-inch" | tail -n 1 | grep -oE "[0-9A-F-]{36}")
[ -n "$pad" ] || pad=$(xcrun simctl list devices available | grep iPad | tail -n 1 | grep -oE "[0-9A-F-]{36}")
xcrun simctl list devices available | grep "$pad"
xcrun simctl boot "$pad"
xcrun simctl bootstatus "$pad" -b > /dev/null
xcrun simctl install "$pad" "$app" || exit 1

# A small book, made here.
book=$PWD/Platero.html
{
  echo '<html lang="es"><head><meta charset="utf-8"><title>Platero y yo</title><meta name="author" content="Juan Ramón Jiménez"></head><body><h1>Platero</h1>'
  for i in $(seq 1 30); do
    echo '<p>Platero es pequeño, peludo, suave; tan blando por fuera, que se diría todo de algodón, que no lleva huesos. Sólo los espejos de azabache de sus ojos son duros cual dos escarabajos de cristal negro.</p>'
    echo '<p>Lo dejo suelto y se va al prado, y acaricia tibiamente con su hocico, rozándolas apenas, las florecillas rosas, celestes y gualdas.</p>'
  done
  echo '</body></html>'
} > "$book"

failed=0
shot() {   # <name> <arguments>...
  local name=$1; shift
  local data="$PWD/data-$name"
  rm -rf "$data"
  xcrun simctl launch --terminate-running-process --stdout="$PWD/$out/$name.txt" --stderr="$PWD/$out/$name.err.txt" "$pad" "$id" "$@" --data-folder "$data" || failed=1
  sleep "${WAIT:-14}"
  xcrun simctl io "$pad" screenshot "$out/$name.png" 2> /dev/null
  if ! xcrun simctl spawn "$pad" launchctl list | grep -q "$id"; then echo "$name: the app isn't running any more"; failed=1; fi
  head -c 1500 "$out/$name.err.txt" 2> /dev/null
}
WAIT=20 shot start
shot library --screenshot x --book "$book" --screen library
shot page --screenshot x --book "$book"
shot menu --screenshot x --book "$book" --screen menu
shot look --screenshot x --book "$book" --part look
shot night --screenshot x --book "$book" --theme night --select
shot settings --screenshot x --screen settings
shot words --screenshot x --screen words
shot guide --screenshot x --screen guide
shot conversation --screenshot x --screen conversation
shot stats --screenshot x --screen stats
xcrun simctl spawn "$pad" log show --last 6m --predicate 'process == "Biblioglot" AND messageType >= 16' --style compact 2> /dev/null | tail -n 40 > "$out/log.txt"
ls "$HOME/Library/Logs/DiagnosticReports" 2> /dev/null | grep -i biblioglot && cp "$HOME/Library/Logs/DiagnosticReports"/Biblioglot* "$out/" 
xcrun simctl shutdown "$pad"
exit $failed
