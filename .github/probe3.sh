#!/bin/sh
# check-mp4quit and check-hover-sweep, each 15 times beside check-i18n-shots
# (the heaviest check, as in make check's parts), the failing walks' shots
# and logs kept in probe-out/ for the artifact
set -u
mkdir -p probe-out
uptime
( make check-i18n-shots > probe-out/load.log 2>&1 ) &
LOAD=$!
for i in $(seq 1 15); do
	python3 tools/mp4quit-check.py > probe-out/mp4quit-$i.txt 2>&1
	r=$?
	echo "mp4quit $i exit $r $(date +%T)"
	if [ $r != 0 ]; then
		d=$(sed -n 's/.*logs and shots in \(.*\))$/\1/p' probe-out/mp4quit-$i.txt)
		[ -n "$d" ] && cp -R "$d" probe-out/mp4quit-$i-kept
	fi
	python3 tools/hover-sweep-check.py > probe-out/hover-$i.txt 2>&1
	echo "hover-sweep $i exit $? $(date +%T)"
done
uptime
kill $LOAD 2>/dev/null
wait
grep -h -E 'FAIL|row ' probe-out/mp4quit-*.txt probe-out/hover-*.txt | sed -E 's/\(shot: [^)]*\)//' | sort | uniq -c
true
