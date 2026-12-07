. "${EXECDIR}/util-regress.sh"

_builddir="${TSHDIR}/2024-10-19.1"

if testcase "robsd-regress: timeout"; then
	mkdir -p "${_builddir}/tmp"
	robsd_config -R - <<-EOF
	robsddir "${TSHDIR}"
	regress "test/timeout" root
	EOF
	echo "${_builddir}" >"${TSHDIR}/.running"
	mkdir -p "${TSHDIR}/regress/test/timeout"
	cat <<EOF >>"${TSHDIR}/regress/test/timeout/Makefile"
regress:
	sleep 5
EOF
	cat <<-EOF >"${_builddir}/timeout.log"
==== timeout ====
	EOF

	_err=0
	(
		setmode robsd-regress &&
		DETACH=0 ROBSDEXEC="${ROBSDEXEC} -T" \
			step_exec -l "${_builddir}/timeout.log" -s test/timeout
	) >/dev/null || _err="$?"
	if [ "${_err}" -ne 124 ]; then
		fail "expected exit timeout, got ${_err}"
	fi
fi

if testcase "canvas: arguments splice"; then
	mkdir -p "${_builddir}/tmp"
	robsd_config -c - <<-EOF
	canvas-dir "${TSHDIR}"
	step "test" command { "sh" "${TSHDIR}/command.sh" "\${@}" }
	EOF
	echo "${_builddir}" >"${TSHDIR}/.running"
	cat <<-'EOF' >>"${TSHDIR}/command.sh"
	echo $#
	for _a; do echo $_a; done
	EOF
	printf 'a a\0b b\0c c\0' >"${_builddir}/arguments"

	if ! (setmode canvas && DETACH=1 step_exec -l "${TMP1}" -s test); then
		fail - "expected exit zero" <"${TMP1}"
	fi
	assert_file - "${TMP1}" <<-EOF
	3
	a a
	b b
	c c
	EOF
fi

if testcase "canvas: arguments empty"; then
	mkdir -p "${_builddir}/tmp"
	robsd_config -c - <<-EOF
	canvas-dir "${TSHDIR}"
	step "test" command { "sh" "${TSHDIR}/command.sh" "\${@}" }
	EOF
	echo "${_builddir}" >"${TSHDIR}/.running"
	cat <<-'EOF' >>"${TSHDIR}/command.sh"
	echo $#
	for _a; do echo "<${_a}>"; done
	EOF
	printf 'a\0\0b' >"${_builddir}/arguments"

	if ! (setmode canvas && DETACH=1 step_exec -l "${TMP1}" -s test); then
		fail - "expected exit zero" <"${TMP1}"
	fi
	assert_file - "${TMP1}" <<-EOF
	3
	<a>
	<>
	<b>
	EOF
fi

if testcase "canvas: arguments interpolation"; then
	mkdir -p "${_builddir}/tmp"
	robsd_config -c - <<-EOF
	canvas-dir "${TSHDIR}"
	step "test" command { "sh" "${TSHDIR}/command.sh" "prefix \${@} suffix" }
	EOF
	echo "${_builddir}" >"${TSHDIR}/.running"
	cat <<-'EOF' >>"${TSHDIR}/command.sh"
	echo $# $@
	EOF
	printf 'a\0b\0c\0' >"${_builddir}/arguments"

	if ! (setmode canvas && DETACH=1 step_exec -l "${TMP1}" -s test); then
		fail - "expected exit zero" <"${TMP1}"
	fi
	assert_file - "${TMP1}" <<-EOF
	1 prefix a b c suffix
	EOF
fi

if testcase "canvas: arguments absent"; then
	mkdir -p "${_builddir}/tmp"
	robsd_config -c - <<-EOF
	canvas-dir "${TSHDIR}"
	step "test" command { "sh" "${TSHDIR}/command.sh" "\${@}" }
	EOF
	echo "${_builddir}" >"${TSHDIR}/.running"
	cat <<-'EOF' >>"${TSHDIR}/command.sh"
	echo $# $@
	EOF

	if ! (setmode canvas && DETACH=1 step_exec -l "${TMP1}" -s test); then
		fail - "expected exit zero" <"${TMP1}"
	fi
	assert_file - "${TMP1}" <<-EOF
	0
	EOF
fi
