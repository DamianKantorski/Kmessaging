#!/usr/bin/env fish
# Memory profile of whatevr-kde on this machine. Writes everything into
# tools/profile/ next to this script. Needs: heaptrack (pacman -S heaptrack).
set dir (status dirname)
set out $dir/profile
mkdir -p $out

function rollup -a name pid
    printf '%-28s ' $name
    awk '/^Rss/{r=$2}/^Pss:/{p=$2}/^Private_Dirty/{d=$2}END{printf "RSS %4d MiB  PSS %4d MiB  prywatna %4d MiB\n", r/1024, p/1024, d/1024}' /proc/$pid/smaps_rollup
end

pkill -x whatevr-kde; sleep 1

echo "== 1. pusta aplikacja Kirigami (punkt odniesienia)"
/usr/lib/qt6/bin/qml $dir/empty-kirigami.qml >/dev/null 2>&1 &
set p $last_pid; sleep 8
rollup "pusta Kirigami" $p | tee $out/summary.txt
kill $p; sleep 1

echo "== 2. whatevr-kde: sama lista czatów (nic nie klikaj przez 20 s)"
whatevr-kde >/dev/null 2>&1 &
set p $last_pid; sleep 20
rollup "whatevr-kde po 20 s" $p | tee -a $out/summary.txt
# where the private memory sits: the biggest mappings and the libraries
pmap -x $p | sort -k4 -n | tail -25 > $out/pmap-top.txt
pmap -x $p | awk '{print $NF}' | sort | uniq -c | sort -rn | head -40 > $out/pmap-libs.txt
grep -E '^(Rss|Pss|Private|Anonymous)' /proc/$p/smaps_rollup > $out/rollup.txt
kill $p; sleep 2

echo "== 3. heaptrack: uruchomi się whatevr-kde; poużywaj go ok. minuty"
echo "   (otwórz kilka czatów), potem zakończ z menu ikony w zasobniku: Zakończ"
heaptrack -o $out/heaptrack whatevr-kde >/dev/null 2>&1

echo
echo "Gotowe: "(ls $out)
cat $out/summary.txt
