#!/bin/bash
# align_ssds_and_magnet.sh: align the SSDs, the magnet (x, y, roll) and the beam-momentum scale together.
#
#   align_ssds_and_magnet.sh fit   <config>   iterate until converged, then check the charge split
#   align_ssds_and_magnet.sh check <config>   only check the charge split at the given constants and magnet
#
# The config is a short file of NAME=value lines (see example.cfg). Any setting can be overridden for one run:
#   MAGNET_STEP=1 align_ssds_and_magnet.sh fit my.cfg
# How it works, and what the output means: README.md next to this script.
#
# Settings                    (default)
#   HIGH_MOMENTUM_RUNS        120 GeV runs: pin down the SSDs (the tracks barely bend)            (none)
#   NEGATIVE_RUNS             low-momentum runs, negative beam: the bend makes the magnet visible
#   POSITIVE_RUNS             low-momentum runs, positive beam
#   LOW_MOMENTUM_GEV          |p| of those runs in GeV
#   START_CONSTANTS           SSD constants to start from (relative paths: relative to the config)
#   START_MAGNET              reco magnet to start from: "x_mm y_mm roll_mrad"
#   FREE_LABELS               pede labels to free on top of Alignment/mp2/steer_all.txt           (none)
#   FIX_LABELS                pede labels to fix on top of steer_all.txt                         (none)
#   SCALE_PER_CHARGE          yes: separate momentum-scale labels for the negative (9101) and positive (9102) runs,
#                             in case the beam momentum differs by polarity                      (no)
#   TWIST_CONSTRAINT          how the twist weak mode (SSD rotations linear in z <-> magnet roll) is removed:
#                             yes: pede constraint, no net rotation correction linear in z        (yes)
#                             no:  fix a station's rotation instead, e.g. FIX_LABELS="4004 4104" (station 4)
#                             The magnet roll depends on this choice (2026 data: -62.1 vs -67.8 mrad; wiki:
#                             Twist weak-mode choice); the charge split does not.
#   RAW_DIR                   raw files in RAW_DIR/<run>/*.root
#   PARALLEL                  raw files reconstructed at the same time                            (4)
#   OUTPUT                    output folder                                                     (./<config name>)
#   GRID                      yes: reconstruct each pass on the grid (one job per raw file, official
#                             emphprod submit_emph_art.py; run the script on a gpvm, AL9 shell, with a valid
#                             Kerberos ticket and token); RAW_DIR is then a /pnfs folder           (no)
#   GRID_PAYLOAD              payload tarball (code + build) for the grid jobs (required with GRID=yes)
#
# Advanced (rarely needed; override like any setting, e.g. SCALE_ERRORS=5 align_ssds_and_magnet.sh fit my.cfg)
#   MAGNET_STEP               starting fraction of the magnet correction applied per pass. Each magnet
#                             parameter keeps its own step and halves it when its correction changes sign
#                             (overshooting); otherwise the step stays                          (1)
#   MAX_PASSES                stop if not converged after this many passes                      (10)
#   MOMENTUM_PRIOR            beam-momentum prior of the low-momentum runs                       (0.05 = 5%)
#   SCALE_ERRORS              pede inflates the hit errors by this factor (keeps tracks while rough) (10)
#   PEDE_ITERATIONS           pede's own iteration limit (steer_all.txt's 3 is too few)          (20)
#   ALLOWED_MISSING_FILES     raw files per set that may fail before a pass counts as failed      (3)
#   PEDE                      the pede command                     (pede in PATH, else the one on CVMFS)
#   GDML                      geometry (ConstBase/Geometry/phase1c_Empty_7S.gdml; magnet at x=0 y=0)
#   JOB_FCL_EXTRA             extra fcl lines for every job, e.g. for simulation
#   GRID_OUTPUT               PNFS folder for the grid jobs' output (one subfolder per set and pass)
#                                                   (/pnfs/emphatic/scratch/users/$USER/datamag/align/<config name>)
#   EMPHPROD                  emphprod checkout with submit_emph_art.py          (emphprod next to emphaticsoft)
#   GRID_TIMEOUT              hours to wait for a set's grid jobs                                (12)
#   GRID_TOKEN_CMD            run before each submission to refresh the token
#                                                   (htgettoken --nooidc -a htvaultprod.fnal.gov -i emphatic)
#   EXTRA_CONSTRAINTS         file of extra pede constraint blocks added to every pass's steering, e.g. to remove a
#                             weak mode opened by FREE_LABELS (relative path: relative to the config)   (none)
#                             JOB_FCL_EXTRA="physics.producers.clust.CheckDQ: false"              (none)
set -u
script=$(readlink -f "$0"); here=$(dirname "${script}"); soft=$(cd "${here}/../.." && pwd)

# --- running art on raw files (also called by the container job) ---------------------------------------------------
run_one_file() {  # <set dir> <raw file>: Mille file m_<run>_<subrun>.bin and logs/<run>_<subrun>.log in <set dir>
	local dir=$1 f=$2 id work rc
	id=$(basename "$f" | sed -n 's/.*_r\([0-9]*\)_s\([0-9]*\).*/\1_\2/p')
	[ -n "${id}" ] || id=$(basename "$(dirname "$f")")_$(basename "$f" .root)   # e.g. simulation: RAW_DIR/<run>/0001.root
	work=${dir}/tmp/${id}
	[ -s "${dir}/m_${id}.bin" ] && return 0
	mkdir -p "${work}" "${dir}/logs" && cd "${work}" || return 1
	cp "${dir}/geometry.gdml" "${dir}/ssd_align.txt" . && ln -sfn "${soft}/ConstBase/Geometry/GDMLSchema" GDMLSchema
	art -c "${dir}/job.fcl" -s "$f" > art.log 2>&1; rc=$?
	grep -v "^Signed distance:" art.log | tail -200 > "${dir}/logs/${id}.log"
	[ ${rc} = 0 ] && [ -s m.bin ] && mv m.bin "${dir}/m_${id}.bin"
	echo "${id} art exit ${rc}"; cd "${dir}" && rm -rf "${work}"
}
run_files() {  # <set dir> <parallel> <file>...
	local dir=$1 n=$2; shift 2
	printf '%s\n' "$@" | xargs -P "${n}" -I{} bash "${script}" _one "${dir}" {}
}
case ${1:-} in
	_one) run_one_file "$2" "$3"; exit ;;
	_files) shift; run_files "$@"; exit ;;
	fit|check) mode=$1 ;;
	*) sed -n '2,8p' "${script}" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
config=$(readlink -f "${2:?usage: align_ssds_and_magnet.sh fit|check <config>}")

# --- settings: defaults < config < command line ----------------------------------------------------------------------
names="HIGH_MOMENTUM_RUNS NEGATIVE_RUNS POSITIVE_RUNS LOW_MOMENTUM_GEV START_CONSTANTS START_MAGNET FREE_LABELS FIX_LABELS
	TWIST_CONSTRAINT SCALE_PER_CHARGE JOB_FCL_EXTRA EXTRA_CONSTRAINTS RAW_DIR PARALLEL OUTPUT GRID GRID_PAYLOAD GRID_OUTPUT EMPHPROD GRID_TIMEOUT GRID_TOKEN_CMD MAGNET_STEP MAX_PASSES MOMENTUM_PRIOR SCALE_ERRORS PEDE_ITERATIONS
	ALLOWED_MISSING_FILES PEDE GDML"
declare -A cmdline; for v in ${names}; do printenv "${v}" > /dev/null && cmdline[$v]=$(printenv "${v}"); done
HIGH_MOMENTUM_RUNS=""; FREE_LABELS=""; FIX_LABELS=""; TWIST_CONSTRAINT=yes; SCALE_PER_CHARGE=no; JOB_FCL_EXTRA=""; EXTRA_CONSTRAINTS=""; RAW_DIR=""; PARALLEL=4; OUTPUT=""
GRID=no; GRID_PAYLOAD=""; GRID_OUTPUT=""; EMPHPROD=$(cd "${soft}/.." && pwd)/emphprod; GRID_TIMEOUT=12
GRID_TOKEN_CMD="htgettoken --nooidc -a htvaultprod.fnal.gov -i emphatic"
MAGNET_STEP=1; MAX_PASSES=10; MOMENTUM_PRIOR=0.05; SCALE_ERRORS=10; PEDE_ITERATIONS=20; ALLOWED_MISSING_FILES=3
PEDE=$(command -v pede || ls /cvmfs/emphatic.opensciencegrid.org/products/millepede_ii/*/*/bin/pede 2>/dev/null | tail -1)
GDML=${soft}/ConstBase/Geometry/phase1c_Empty_7S.gdml
# shellcheck disable=SC1090
source "${config}" || { echo "cannot read ${config}"; exit 1; }
for v in "${!cmdline[@]}"; do printf -v "$v" '%s' "${cmdline[$v]}"; done
for v in NEGATIVE_RUNS POSITIVE_RUNS LOW_MOMENTUM_GEV START_CONSTANTS START_MAGNET; do
	[ -n "${!v:-}" ] || { echo "${v} is not set in ${config}"; exit 1; }; done
case ${START_CONSTANTS} in /*) ;; *) START_CONSTANTS=$(dirname "${config}")/${START_CONSTANTS} ;; esac
START_CONSTANTS=$(readlink -f "${START_CONSTANTS}"); case ${EXTRA_CONSTRAINTS} in ""|/*) ;; *) EXTRA_CONSTRAINTS=$(dirname "${config}")/${EXTRA_CONSTRAINTS} ;; esac; name=$(basename "${config}" .cfg); OUTPUT=${OUTPUT:-${PWD}/${name}}
GRID_OUTPUT=${GRID_OUTPUT:-/pnfs/emphatic/scratch/users/${USER:-$(id -un)}/datamag/align/${name}}
mkdir -p "${OUTPUT}" && cd "${OUTPUT}" || exit 1
log() { echo "$(date '+%F %T %Z') $*" | tee -a log.txt; }
for v in ${names}; do printf '%s="%s"\n' "${v}" "${!v-}"; done > settings.txt
for v in "${!cmdline[@]}"; do log "setting from the command line / environment (overrides the config): ${v}=${cmdline[$v]}"; done
for f in "${START_CONSTANTS}" ${EXTRA_CONSTRAINTS:+"${EXTRA_CONSTRAINTS}"} "${GDML}" "${soft}/Alignment/mp2/steer_all.txt"; do [ -s "${f}" ] || { log "missing ${f}"; exit 1; }; done
command -v "${PEDE}" > /dev/null || { log "pede not found: set PEDE"; exit 1; }
if [ "${GRID}" = yes ]; then
	[ -s "${GRID_PAYLOAD}" ] || { log "GRID=yes needs GRID_PAYLOAD (payload tarball)"; exit 1; }
	[ -f "${EMPHPROD}/emphgridutils/bin/submit_emph_art.py" ] || { log "no submit_emph_art.py in EMPHPROD=${EMPHPROD}"; exit 1; }
	command -v jobsub_submit > /dev/null || { log "GRID=yes: jobsub_submit not found (run on a gpvm, AL9 shell)"; exit 1; }
	mkdir -p "${GRID_OUTPUT}" || { log "cannot create ${GRID_OUTPUT}"; exit 1; }
fi
case ${TWIST_CONSTRAINT} in
	yes) for l in ${FIX_LABELS}; do [ "${l: -1}" = 4 ] && log "warning: FIX_LABELS fixes rotation ${l} and TWIST_CONSTRAINT=yes also removes the twist weak mode; normally use one of the two"; done ;;
	no) echo " ${FIX_LABELS} " | grep -qE ' [0-9]+4 ' || log "warning: TWIST_CONSTRAINT=no and no rotation in FIX_LABELS: the twist weak mode is free (magnet roll undetermined)" ;;
	*) log "TWIST_CONSTRAINT must be yes or no"; exit 1 ;;
esac

# --- one set of runs: job inputs, reconstruction, check that enough Mille files came back ------------------------------
reconstruct() {  # <set dir> high|low <constants> "<x y roll>" <runs> [scale label, default 9101]
	local dir=$1 kind=$2 constants=$3 runs=$5 label=${6:-9101} x y roll files want
	read -r x y roll <<< "$4"; mkdir -p "${dir}"
	grep -q '<position name="magnet_pos" x="0" y="0"' "${GDML}" || { log "${GDML}: magnet not at x=0 y=0"; return 1; }
	sed "s|<position name=\"magnet_pos\" x=\"0\" y=\"0\"|<position name=\"magnet_pos\" x=\"${x}\" y=\"${y}\"|" "${GDML}" > "${dir}/geometry.gdml"
	cp "${constants}" "${dir}/ssd_align.txt"
	{ cat "${here}/alignment_job.fcl"; echo "# set by align_ssds_and_magnet.sh for this pass"
	  echo "physics.producers.singletrackalignmentKalman.MagnetRecoRoll: ${roll}"
	  if [ "${kind}" = low ]; then
		echo "physics.producers.singletrackalignmentKalman.BeamMomentum: ${LOW_MOMENTUM_GEV}"
		echo "physics.producers.singletrackalignmentKalman.QoverPPriorRel: ${MOMENTUM_PRIOR}"
		echo "physics.producers.singletrackalignmentKalman.QoverPScaleLabel: ${label}"
	  fi
	  [ -n "${JOB_FCL_EXTRA}" ] && printf '%s\n' "${JOB_FCL_EXTRA}"
	} > "${dir}/job.fcl"
	files=$(for r in ${runs}; do ls "${RAW_DIR}/${r}"/*.root 2>/dev/null; done); want=$(echo "${files}" | grep -c .)
	[ "${want}" -gt 0 ] || { log "no raw files for runs ${runs} in RAW_DIR=${RAW_DIR}"; return 1; }
	if [ "${GRID}" = yes ]; then grid_reconstruct "${dir}" "${files}" || return 1
	else run_files "${dir}" "${PARALLEL}" ${files} > "${dir}/run.log" 2>&1; fi
	local got; got=$(ls "${dir}"/m_*.bin 2>/dev/null | wc -l)
	[ "${got}" -ge $((want - ALLOWED_MISSING_FILES)) ] || { log "${dir}: only ${got} of ${want} Mille files"; return 1; }
}

# --- grid: one job per raw file through the official submit_emph_art.py; wait; link each job's Mille file ------------
grid_reconstruct() {  # <set dir> <raw files, one per line>
	local dir=$1 files=$2 out want back k f id t0
	if [ -s "${dir}/grid_output.txt" ]; then   # submitted before (script restarted): wait for those jobs
		out=$(cat "${dir}/grid_output.txt"); log "${dir}: waiting for the grid jobs in ${out}"
	else
		out=${GRID_OUTPUT}/$(echo "${dir#"${OUTPUT}"/}" | tr / _)_$(date +%m%d_%H%M%S)
		echo "${files}" | grep . > "${dir}/grid_files.txt"
		[ -n "${GRID_TOKEN_CMD}" ] && { timeout 300 ${GRID_TOKEN_CMD} > "${dir}/token.log" 2>&1 || log "warning: token refresh failed (${dir}/token.log)"; }
		# the override lines: no event products in the art output file (the official wrapper always passes -o);
		# with them, the job also runs our job.fcl from its input folder
		# one submission at a time (parallel jobsub calls clash), retried twice on failure
		local try; for try in 1 2 3; do
		( cd "${dir}" && flock /tmp/jobsub_submit_$(id -un).lock python3 "${EMPHPROD}/emphgridutils/bin/submit_emph_art.py" reco --stdin \
			--payload-tarball "${GRID_PAYLOAD}" --output "${out}" --extra-file geometry.gdml --extra-file ssd_align.txt \
			--fcl-override 'outputs.out1: { module_type: RootOutput fileName: "dropped.root" outputCommands: ["drop *"] }' \
			--fcl-override 'physics.stream1: [ out1 ]' --fcl-override 'physics.end_paths: [ stream1 ]' \
			job.fcl < grid_files.txt ) > "${dir}/submit.log" 2>&1
		grep -q "Use job id" "${dir}/submit.log" && ! grep -q "BAILING OUT" "${dir}/submit.log" && break
		log "${dir}: grid submission failed, try ${try} (${dir}/submit.log)"; cp "${dir}/submit.log" "${dir}/submit_failed${try}.log"
		[ "${try}" = 3 ] && return 1
		out=${out}_retry${try}; sleep 300
		done
		echo "${out}" > "${dir}/grid_output.txt"
		log "${dir}: $(grep -c . "${dir}/grid_files.txt") grid jobs -> ${out} ($(grep -o 'job id [^ ]*' "${dir}/submit.log"))"
	fi
	want=$(grep -c . "${dir}/grid_files.txt"); t0=$(date +%s)
	while :; do   # a job's folder appears when it ends (stage-out), with or without a Mille file
		back=$(ls -d "${out}"/job_* 2>/dev/null | wc -l)
		[ "${back}" -ge "${want}" ] && break
		[ $(($(date +%s) - t0)) -ge $((GRID_TIMEOUT * 3600)) ] && { log "${dir}: ${back} of ${want} grid jobs back after ${GRID_TIMEOUT} h"; break; }
		sleep 120
	done
	sleep 60   # let the last stage-outs finish
	k=0
	while read -r f; do   # job_<k> ran line k+1 of the input list
		id=$(basename "${f}" | sed -n 's/.*_r\([0-9]*\)_s\([0-9]*\).*/\1_\2/p')
		[ -s "${out}/job_${k}/m.bin" ] && ln -sfn "${out}/job_${k}/m.bin" "${dir}/m_${id}.bin"
		k=$((k + 1))
	done < "${dir}/grid_files.txt"
}

# --- the low-momentum runs: one set (scale label 9101), or one per charge (9101 negative, 9102 positive) -------------
reconstruct_low() {  # <pass dir> <constants> "<x y roll>"
	if [ "${SCALE_PER_CHARGE}" = yes ]; then
		reconstruct "$1/low_negative" low "$2" "$3" "${NEGATIVE_RUNS}" 9101 & local a=$!
		reconstruct "$1/low_positive" low "$2" "$3" "${POSITIVE_RUNS}" 9102; local rb=$?
		wait "${a}" && return "${rb}"
	else
		reconstruct "$1/low" low "$2" "$3" "${NEGATIVE_RUNS} ${POSITIVE_RUNS}"
	fi
}

# --- the charge split: the magnet fitted run by run with the SSDs fixed, + runs against - runs ---------------------------
check_charge_split() {  # <pass dir>: uses its low-momentum set(s)
	local set=$1 r
	mkdir -p result/per_run
	for r in ${NEGATIVE_RUNS} ${POSITIVE_RUNS}; do
		mkdir -p "result/per_run/${r}"
		{ echo Cfiles; ls "${set}"/low*/m_*"${r}"_*.bin
		  printf '\nentries 5 5\nmethod inversion %s 0.1\nchiscut 30. 6.\nprintcounts\nscaleerrors %s\n\nparameter\n' "${PEDE_ITERATIONS}" "${SCALE_ERRORS}"
		  # every SSD label of every sensor in the geometry is fixed: only the magnet, the scale and the tracks are free
		  grep -o 'name="ssdsensor_[0-9]*_[0-9]*_[0-9]*_pos"' "${GDML}" | tr '_' ' ' | awk '{for (k = 1; k <= 4; ++k) print $2*1000 + $3*100 + $4*10 + k, "0. -1."}'
		} > "result/per_run/${r}/steer.txt"
		( cd "result/per_run/${r}" && rm -f millepede.* && "${PEDE}" -i steer.txt > pede.out 2>&1 )
		awk -v r="${r}" '$1==9001{x=$2" "$5} $1==9002{y=$2" "$5} $1==9003{z=$2" "$5} END{print r, x, y, z}' "result/per_run/${r}/millepede.res"
	done > result/per_run/magnet.txt
	python3 - result/per_run/magnet.txt "${POSITIVE_RUNS}" > result/charge_split.txt <<-'EOF'
	import sys
	pos = set(sys.argv[2].split()); rows = [l.split() for l in open(sys.argv[1]) if len(l.split()) == 7]
	print("Magnet fitted run by run (SSDs fixed): correction to the reco magnet +- error")
	print("run  beam   x_B (mm)          y_B (mm)          phi_B (mrad)")
	for r in rows:
	    print(f"{r[0]}   {'+' if r[0] in pos else '-'}    " + "  ".join(f"{float(r[i]):+.3f} +- {float(r[i + 1]):.3f}" for i in (1, 3, 5)))
	print("\nCharge split (+ beam minus - beam; a correct geometry gives ~0):")
	for i, label, unit in ((1, "x_B", "mm"), (3, "y_B", "mm"), (5, "phi_B", "mrad")):
	    m = {}
	    for q in (True, False):
	        v = [(float(r[i]), float(r[i + 1])) for r in rows if (r[0] in pos) == q]
	        w = sum(1 / e ** 2 for _, e in v); m[q] = (sum(x / e ** 2 for x, e in v) / w, w ** -0.5)
	    print(f"  {label:6s} {m[True][0] - m[False][0]:+.3f} +- {(m[True][1] ** 2 + m[False][1] ** 2) ** 0.5:.3f} {unit}")
	EOF
	cat result/charge_split.txt; log "charge split written to ${OUTPUT}/result/charge_split.txt"
}

# --- the twist constraint: sum over sensors of (z_station - mean z) x rotation correction = 0 -----------------------------
twist_constraint() {
	awk '/name="ssdStation[0-9]+_shift"/ {match($0, /ssdStation[0-9]+/); s = substr($0, RSTART + 10, RLENGTH - 10)
		match($0, /value="[^"]*"/); z[s] = substr($0, RSTART + 7, RLENGTH - 8)}
	     /name="ssdsensor_[0-9]+_[0-9]+_[0-9]+_pos"/ {match($0, /ssdsensor_[0-9]+_[0-9]+_[0-9]+/); split(substr($0, RSTART, RLENGTH), a, "_")
		lab[++n] = a[2] * 1000 + a[3] * 100 + a[4] * 10 + 4; st[n] = a[2]}
	     END {for (i = 1; i <= n; i++) m += z[st[i]]; m /= n
		print "\nConstraint 0.   ! no net twist: sum of (z_station - mean z) x rotation correction = 0 (TWIST_CONSTRAINT)"
		for (i = 1; i <= n; i++) printf "%d %.3f\n", lab[i], z[st[i]] - m}' "${GDML}"
}

# --- check: one low-momentum set at the given constants and magnet, then the charge split ------------------------------
if [ "${mode}" = check ]; then
	log "check: runs ${NEGATIVE_RUNS} / ${POSITIVE_RUNS} at ${LOW_MOMENTUM_GEV} GeV, constants ${START_CONSTANTS}, magnet ${START_MAGNET}"
	reconstruct_low "${OUTPUT}/check" "${START_CONSTANTS}" "${START_MAGNET}" || { log "reconstruction failed"; exit 1; }
	check_charge_split "${OUTPUT}/check"; exit 0
fi

# --- fit: passes until every correction is smaller than its error ------------------------------------------------------
[ -f start/constants.txt ] || { mkdir -p start; cp "${START_CONSTANTS}" start/constants.txt; echo "${START_MAGNET}" > start/magnet.txt
	echo "${MAGNET_STEP} ${MAGNET_STEP} ${MAGNET_STEP}" > start/magnet_steps.txt; echo "0 0 0" > start/magnet_corrections.txt
	log "fit ${name}: start constants ${START_CONSTANTS}, magnet ${START_MAGNET}"
	echo "pass | magnet used (x y roll) | corrections: x +- err, y +- err, roll +- err | momentum scale +- err | corrections >= error" > passes.txt; }
pass=1; prev=start
while [ -f "pass${pass}/new_constants.txt" ]; do prev=pass${pass}; pass=$((pass + 1)); done   # continue after the last finished pass
while [ "${pass}" -le "${MAX_PASSES}" ]; do
	p=${OUTPUT}/pass${pass}; constants=${OUTPUT}/${prev}/$([ "${prev}" = start ] && echo constants.txt || echo new_constants.txt)
	magnet=$(cat "${OUTPUT}/${prev}/$([ "${prev}" = start ] && echo magnet.txt || echo new_magnet.txt)")
	log "pass ${pass}: reconstructing with ${constants#${OUTPUT}/} and magnet ${magnet}"
	pids=()
	[ -n "${HIGH_MOMENTUM_RUNS}" ] && { reconstruct "${p}/high" high "${constants}" "${magnet}" "${HIGH_MOMENTUM_RUNS}" & pids+=($!); }
	reconstruct_low "${p}" "${constants}" "${magnet}" & pids+=($!)
	for pid in "${pids[@]}"; do wait "${pid}" || { log "pass ${pass}: reconstruction failed"; exit 1; }; done

	# one pede fit of every Mille file: steer_all.txt with FREE_LABELS freed and FIX_LABELS fixed
	mkdir -p "${p}/pede"
	awk -v b="$(ls "${p}"/*/m_*.bin)" -v se="${SCALE_ERRORS}" -v it="${PEDE_ITERATIONS}" -v fr=" ${FREE_LABELS} " '
		/\.bin[[:space:]]*$/ {next} /^Cfiles/ {print; print b; next} /^method inversion / {$3 = it; print; next}
		/scaleerrors / {print "scaleerrors " se; next} NF >= 3 && index(fr, " " $1 " ") {print $1, $2, "0. ! freed (FREE_LABELS)"; next} {print}' \
		"${soft}/Alignment/mp2/steer_all.txt" > "${p}/pede/steer.txt"
	{ echo; echo parameter; for l in ${FIX_LABELS}; do echo "${l} 0. -1. ! fixed (FIX_LABELS)"; done; } >> "${p}/pede/steer.txt"
	[ "${TWIST_CONSTRAINT}" = yes ] && twist_constraint >> "${p}/pede/steer.txt"
	[ -n "${EXTRA_CONSTRAINTS}" ] && { echo; cat "${EXTRA_CONSTRAINTS}"; } >> "${p}/pede/steer.txt"
	for l in ${FREE_LABELS}; do grep -q "^${l} .*FREE_LABELS" "${p}/pede/steer.txt" || { log "FREE_LABELS: ${l} is not in steer_all.txt"; exit 1; }; done
	( cd "${p}/pede" && rm -f millepede.* && "${PEDE}" -i steer.txt > pede.out 2>&1 )
	res=${p}/pede/millepede.res; [ -s "${res}" ] || { log "pass ${pass}: pede failed, see ${p}/pede/pede.out"; exit 1; }

	read -r cx ex cy ey cr er sc se sc2 se2 <<< "$(awk '$1==9001{a=$2" "$5} $1==9002{b=$2" "$5} $1==9003{c=$2" "$5} $1==9101{d=$2" "$5} $1==9102{f=$2" "$5} END{print a, b, c, d, f}' "${res}")"
	n=$(awk 'NR > 1 && NF >= 5 && $1 < 9100 {d = $2 < 0 ? -$2 : $2; e = $5 < 0 ? -$5 : $5; if (d >= e) n++} END {print n + 0}' "${res}")
	echo "${pass} | ${magnet} | ${cx} ${ex}, ${cy} ${ey}, ${cr} ${er} | ${sc:-} ${se:-}${sc2:+ (positive runs: ${sc2} ${se2})} | ${n}" >> passes.txt
	log "pass ${pass}: magnet corrections x ${cx} +- ${ex} mm, y ${cy} +- ${ey} mm, roll ${cr} +- ${er} mrad; ${n} corrections >= error"
	if [ "${n}" = 0 ]; then
		mkdir -p result; cp "${constants}" result/constants.txt; echo "${magnet}" > result/magnet.txt
		log "converged after ${pass} passes: result/constants.txt, result/magnet.txt (${magnet})"
		check_charge_split "${p}"; exit 0
	fi
	python3 "${soft}/Alignment/mp2/apply_corrections.py" "${constants}" "${res}" "${p}/new_constants.txt" || { log "apply_corrections.py failed"; exit 1; }
	# magnet: each parameter moves by its own step x correction; a step halves when its correction changed sign
	echo "${cx} ${cy} ${cr}" > "${p}/magnet_corrections.txt"
	paste -d' ' <(echo "${magnet}") "${OUTPUT}/${prev}/magnet_steps.txt" "${OUTPUT}/${prev}/magnet_corrections.txt" "${p}/magnet_corrections.txt" | awk '
		function f(v) {return v + 0} {for (i = 1; i <= 3; i++) {s[i] = f($(3 + i)); if (f($(6 + i)) * f($(9 + i)) < 0) s[i] /= 2
		m[i] = f($i) + s[i] * f($(9 + i))}; printf "%.4f %.4f %.3f\n", m[1], m[2], m[3] > "'"${p}"'/new_magnet.txt"
		printf "%g %g %g\n", s[1], s[2], s[3] > "'"${p}"'/magnet_steps.txt"}'
	log "pass ${pass}: next magnet $(cat "${p}/new_magnet.txt") (steps $(cat "${p}/magnet_steps.txt"))"
	prev=pass${pass}; pass=$((pass + 1))
done
log "not converged after ${MAX_PASSES} passes"; exit 1
