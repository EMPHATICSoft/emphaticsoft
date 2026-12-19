#!/bin/bash

mpdir=$(pwd)

begin=$1
mkdir -p $begin
cd $begin

run=$2
declare -i it=0
cont="true"

# Phase 1b runs (see RunHistory.cxx) use the 6-station dsphase1b.gdml geometry.
# nominal must match AlignFilename in RunHistory/service/RunHistory.fcl.
if [ $run -gt 605 ] && [ $run -le 1386 ]; then
  nominal="SSDAlign_1b.txt"
  # default: the no-net-twist steering (patch 31; the Phase 1b default since 10 December 2026).
  # STEER=<file> picks another Phase 1b steering file: steer_all_1b.txt for the old baseline
  # steering without the twist constraint, or one of the z-constraint tests
  steer="${STEER:-steer_all_1b_twist.txt}"
else
  nominal="SSDAlign_1c.txt"
  steer="steer_all.txt"
fi

# measurement-error inflation (pede scaleerrors) on the first pass and on later
# passes; empty means no inflation
scale0=10
scale1=
echo "Using $nominal and $steer for run $run"

emphdir=$3

# the steering file is read from the target directory; copy it there from Alignment/mp2 if needed
if [ ! -f "$mpdir/$steer" ]; then
  if [ -f "$emphdir/emphaticsoft/Alignment/mp2/$steer" ]; then
    cp "$emphdir/emphaticsoft/Alignment/mp2/$steer" "$mpdir/" && echo "Copied $steer from Alignment/mp2 into $mpdir"
  else
    echo "No $steer in $mpdir or in $emphdir/emphaticsoft/Alignment/mp2. Stopping."
    exit 1
  fi
fi

# Every run must start from the blank template: constants left over from an
# earlier run would silently bias every pass.
alignfile="$emphdir/emphaticsoft/ConstBase/Align/$nominal"
if ! awk 'NF >= 9 && $1 !~ /^#/ { rows++; for (i = 4; i <= 9; i++) if ($i + 0 != 0) bad = 1 } END { exit (bad || rows == 0) }' "$alignfile"; then
  echo "$alignfile is not the blank template (restore it with git checkout). Stopping."
  exit 1
fi
# kept to give every sensor a row in each pass's constants (see below)
blank="$mpdir/blank_$nominal"
cp "$alignfile" "$blank"

# pede handles the constraints with Lagrange multipliers (steering keyword withmultipliers), so that
# the errors in millepede.res are right. Empty keeps pede's default, elimination: the same constants,
# but wrong errors for the parameters it eliminates (in Phase 1b the station 5 W shifts and the 5_2_1
# rotation), and the stopping test below uses those errors.
multipliers=yes

# stop when a parameter that had enough accepted entries (pede's entries cut) in the first pass has too
# few in a later one: its tracks now fail pede's outlier cut, pede still fits it from the few left, and
# the constraints pass that noise on to the other parameters (run 1365, 10 December 2026). Empty only
# warns, as before.
entriesguard=yes

# fewer single-track events than this give meaningless constants
minevents=1000

path="${emphdir}/textfiles"
textfile="${path}/all${run}.txt"
echo "Using $textfile"
#logfile="prcj${run}.out"

while [ "$cont" == "true" ]; do
  cd $begin

#  if [ $it -gt 0 ]; then
    sn="shift${it}"
    mkdir $sn
    cd $sn
#  fi

  logfile="prcj${run}_${it}.out"
  [ -f "$logfile" ] && rm "$logfile"
  [ -f "m004.bin" ] && rm "m004.bin"

  ( art -c prod_reco_caf_job.fcl -S $textfile > $logfile ) &
  wait $!
  artstatus=$?
  echo "Done waiting..."
  if [ $artstatus -ne 0 ]; then
    echo "art failed with exit status $artstatus, see $(pwd)/$logfile. Stopping."
    exit 1
  fi
  nused=$(grep -o "Number of events used = [0-9]*" $logfile | tail -1 | awk '{print $NF}')
  if [ -n "$nused" ] && [ "$nused" -lt "$minevents" ]; then
    echo "Only $nused events passed the alignment selection (minimum $minevents), see $(pwd)/$logfile. Stopping."
    exit 1
  fi

  newname="m${run}_s${it}.bin"
  mv m004.bin $newname

  mkdir -p "$mpdir/at_once"

  cp $newname "$mpdir/at_once"

  cd $mpdir

  sed -i "23c\at_once/$newname" $steer

  if [ $it -eq 0 ]; then
    scale=$scale0
  else
    scale=$scale1
  fi
  if [ -n "$scale" ]; then
    sed -i "30c\scaleerrors $scale ! inflate errors" $steer
  else
    sed -i "30c\!scaleerrors 10 ! inflate errors" $steer
  fi
  # the steering file ends with withmultipliers exactly when multipliers is set
  sed -i '/^ *withmultipliers/d' $steer
  if [ -n "$multipliers" ]; then
    sed -i '$a withmultipliers ! constraints by Lagrange multipliers (set in atonce.sh)' $steer
  fi

  # never fall back on a millepede.res (or millepede.cov) left over from an earlier pass
  rm -f millepede.res millepede.end millepede.cov pede.out
  ./pede $steer 2>&1 | tee pede.out

  mp=millepede.res
  if [ ! -f $mp ]; then
    # millepede.log stops before the first iteration in this case; the reason is
    # in millepede.end, and the reject counts are in pede's output just above
    echo "pede did not write $mp ($(cat millepede.end 2>/dev/null || echo 'no millepede.end')). Stopping."
    exit 1
  fi

  mdir="m_${run}_all"
  ssddir="ssd_${run}_all"

  mkdir -p $mdir
  mkdir -p $ssddir

  cp $mp "$mdir/$mp-$run-$it.txt"
  # covariance matrix of the parameters (pede with pede_covariance.patch); none from an unpatched pede
  if [ -f millepede.cov ]; then
    cp millepede.cov "$mdir/millepede.cov-$run-$it.txt"
  fi

  # Stop rather than go on from a pass pede could not solve properly (added 10 December 2026, after run
  # 1365 with the 22-sensor twist constraint ended "converged" on garbage). This pass's millepede.res and
  # millepede.cov are kept in $mdir; its corrections are not applied.
  #  - pede had a rank defect and switched to SUBITO (one step, loose outlier cut); in Phase 1b that
  #    means a parameter with no accepted entries left;
  #  - every correction is exactly zero: nothing was solved, and the stopping test would call it converged;
  #  - with entriesguard set, a parameter had enough accepted entries in pass 0 and has too few now.
  bad=""
  if grep -q "enforcing SUBITO" pede.out; then
    bad="pede had a rank defect and switched to SUBITO mode (its warnings are above)"
  elif awk 'NR > 1 && NF >= 6 && $3 + 0 == 0 { n++; if ($2 + 0 != 0) nz++ } END { exit !(n > 0 && nz == 0) }' $mp; then
    bad="every correction in $mp is exactly zero"
  elif [ -n "$entriesguard" ] && [ $it -gt 0 ]; then
    lost=$(awk 'NR == FNR { if (FNR > 1 && NF >= 6 && $6 + 0 > 0) ok[$1] = 1; next }
                FNR > 1 && NF >= 6 && ($1 in ok) && $6 + 0 < 0 { printf "%s ", $1 }' "$mdir/$mp-$run-0.txt" $mp)
    [ -n "$lost" ] && bad="too few accepted entries now for ${lost}(enough in pass 0)"
  fi
  if [ -n "$bad" ]; then
    echo "Pass $it: $bad. Stopping without applying this pass (see $mpdir/$mdir/$mp-$run-$it.txt)."
    exit 1
  fi

  source mp2emph.sh $mp true $nominal

  # mp2emph.sh writes no row for a sensor that had no hits in this pass, which
  # crashes art (DetGeoMap finds no alignment matrix for it) and shifts the rows
  # addalign.sh pairs up. Rewrite the corrections in the template's order, with
  # zero correction for any sensor pede left out.
  awk 'NR == FNR { if ($1 !~ /^#/ && NF >= 9) corr[$1" "$2" "$3] = $0; next }
       $1 ~ /^#/ || NF < 9 { print; next }
       { key = $1" "$2" "$3
         if (key in corr) print corr[key]
         else printf "%-15s%-15s%-15s%-15s%-15s%-15s%-15s%-15s%-15s\n", $1, $2, $3, 0, 0, 0, 0, 0, 0 }' \
    $nominal "$blank" > $nominal.full && mv $nominal.full $nominal

  newalign="$nominal-$run-ATONCE-$it"
  if [ $it -gt 0 ]; then
    declare -i prev=$it-1;
    previous="$ssddir/$nominal-$run-ATONCE-$prev"

    source addalign.sh $nominal $previous

    mv AlignAdded.txt $newalign
  else
    mv $nominal $newalign
    echo "Made shift $newalign"
  fi  

  cp $newalign "$emphdir/emphaticsoft/ConstBase/Align/"
  cp $newalign $ssddir
  # Stopping case: loop through millepede.res and compare column 4 with 5 until all in 4 are less than respective value in 5.
  # pede gives a parameter with too few accepted entries (count < 0 in column 6, or no error)
  # no step and no error, so it could never pass this test: leave it out and list it instead.
  undetermined=$(awk 'NR > 1 && NF >= 5 && ($5 + 0 == 0 || $6 + 0 < 0) { printf "%s ", $1 }' $mp)
  notyet=$(awk 'NR > 1 && NF >= 5 && $5 + 0 != 0 && $6 + 0 >= 0 {
                  d = $4 < 0 ? -$4 : $4
                  if (d >= $5 + 0) { printf "label %s, %.9f > %.9f", $1, $4, $5; exit } }' $mp)
  if [ -n "$notyet" ]; then
    echo "Not yet: $notyet"
    cont="true"
  else
    cont="false"
  fi
  if [ -n "$undetermined" ]; then
    echo "Too few accepted entries, left out of the convergence test: $undetermined"
  fi

  if [ $it -eq 50 ]; then
    echo "50th iteration reached...well!"
    cont="false"
  fi

  if [ "$cont" == "true" ]; then 
    echo "Iterating again..."
    mv $newalign "$emphdir/emphaticsoft/ConstBase/Align/$nominal"
  fi

  lastres="$mpdir/$mdir/$mp-$run-$it.txt"
  it=$it+1
done

echo "It's dooooone!"
if [ -n "$undetermined" ]; then
  echo "Warning: in the last pass pede had too few accepted entries for $undetermined"
  echo "pede still fitted them from the few entries left, so check their constants; see $lastres (column 6)."
fi
