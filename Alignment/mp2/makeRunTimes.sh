#!/bin/bash
# Start and end time of each Phase 1b run, from the raw DAQ files under /exp/emph/data/raw.
# The raw files are named emdaq_otsdaq_rootOutput_r<run>_s<subrun>_<YYYYMMDD>T<HHMMSS>_1.art, where the
# time (UTC) is when that subrun's file was opened. A run starts at the earliest of these times and ends
# at the modification time of its last file (when that file was closed). The SSD-only files used for the
# alignment carry no times (their subrun and event times are 0), so these files are the source.
#
# Output, one line per run (times as Unix seconds, then date and clock in Fermilab time, CDT):
#   run  start  end  start-date  start-clock  end-clock
# Usage:  makeRunTimes.sh RUN [RUN ...] > runtimes_1b.txt          (RAWDIR=... to search another folder)
raw=${RAWDIR:-/exp/emph/data/raw}
echo "# run start_unix end_unix start_date start_CDT end_CDT   (from the file names and times under $raw)"
for r in "$@"; do
  files=$(find "$raw" -name "emdaq_otsdaq_rootOutput_r${r}_s*_*.art" 2>/dev/null)
  if [ -z "$files" ]; then
    echo "# run $r: no raw files found under $raw"
    continue
  fi
  first=$(echo "$files" | sed -E 's/.*_r'"$r"'_s[0-9]+_([0-9]{8}T[0-9]{6})_.*/\1/' | sort | head -1)
  start=$(date -u -d "$(echo "$first" | sed -E 's/(....)(..)(..)T(..)(..)(..)/\1-\2-\3 \4:\5:\6/')" +%s)
  end=$(stat -c %Y $files | sort -n | tail -1)
  echo "$r $start $end $(TZ=America/Chicago date -d @$start '+%Y-%m-%d %H:%M') $(TZ=America/Chicago date -d @$end '+%H:%M')"
done
