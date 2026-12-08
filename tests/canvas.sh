robsd_mock >"${TMP1}"; read -r _ BINDIR CANVASDIR <"${TMP1}"

setup() {
	unset ROBSDCONF
	mkdir "${CANVASDIR}"

	ROBSDCLEAN="${BINDIR}/robsd-clean"; export ROBSDCLEAN
	cp "${EXECDIR}/robsd-clean" "${ROBSDCLEAN}"
	chmod u+x "${ROBSDCLEAN}"
}

CANVAS="${EXECDIR}/canvas"

if testcase "basic"; then
	robsd_config -c - <<-EOF
	canvas-dir "${CANVASDIR}"
	keep 7
	env { "FOO=foo" "BAR=bar" }
	step "first" command { "sh" "-c" "env | grep -w -e FOO -e BAR" }
	EOF

	if ! PATH="${BINDIR}:${PATH}" sh "${CANVAS}" -d -C "${ROBSDCONF}" \
	   >"${TMP1}" 2>&1; then
		fail - "expected exit zero" <"${TMP1}"
	fi

	if grep -q 'skipping steps' "${TMP1}"; then
		fail - "expected no steps to be skipped" <"${TMP1}"
	fi

	_builddir="$(find "${ROBSDDIR}" -mindepth 1 -maxdepth 1 -type d)"
	_steps="$(step_path "${_builddir}")"
	step_eval -n first "${_steps}"
	_log="${_builddir}/$(step_value log)"
	assert_file - "${_log}" <<-EOF
	FOO=foo
	BAR=bar
	EOF
fi

if testcase "skip"; then
	robsd_config -c - <<-EOF
	canvas-dir "${CANVASDIR}"
	skip { "first" }
	step "first" command { "true" }
	step "second" command { "true" }
	EOF

	if ! sh "${CANVAS}" -d -C "${ROBSDCONF}" -s second >"${TMP1}" 2>&1; then
		fail - "expected exit zero" <"${TMP1}"
	fi

	_builddir="$(find "${ROBSDDIR}" -mindepth 1 -maxdepth 1 -type d)"
	_steps="$(step_path "${_builddir}")"
	step_eval -n first "${_steps}"
	if [ "$(step_value skip)" -ne 1 ]; then
		fail "expected first to be skipped"
	fi
	step_eval -n second "${_steps}"
	if [ "$(step_value skip)" -ne 1 ]; then
		fail "expected second to be skipped"
	fi
fi

if testcase "arguments"; then
	robsd_config -c - <<-EOF
	canvas-dir "${CANVASDIR}"
	step "test" command { "sh" "${TSHDIR}/test.sh" "\${@}" }
	EOF
	cat <<-'EOF' >"${TSHDIR}/test.sh"
	echo $#
	for _a; do echo $_a; done
	EOF

	if ! sh "${CANVAS}" -d -C "${ROBSDCONF}" -- "a a" "b b" "c c" >"${TMP1}" 2>&1; then
		fail - "expected exit zero" <"${TMP1}"
	fi

	_builddir="$(find "${ROBSDDIR}" -mindepth 1 -maxdepth 1 -type d)"
	_steps="$(step_path "${_builddir}")"
	step_eval -n test "${_steps}"
	assert_file - "${_builddir}/$(step_value log)" <<-EOF
	3
	a a
	b b
	c c
	EOF
fi
