_builddir="${TSHDIR}/2026-11-18.1"

if testcase "basic"; then
	robsd_config - <<-EOF
	robsddir "${TSHDIR}"
	EOF
	mkdir -p "${_builddir}"
	echo "${_builddir}" >"${TSHDIR}/.running"
	cat <<-EOF >"${_builddir}/report"
	Subject: robsd: test: ok

	> stats
	Status: ok
	EOF
	cat <<-EOF >"${_builddir}/report.html"
	<html>
	</html>
	EOF

	report_mail >"${TMP1}"
	_boundary="$(sed -n -e 's/^Content-Type: multipart.*boundary="\(.*\)"$/\1/p' "${TMP1}")"
	if [ -z "${_boundary}" ]; then
		fail - "expected boundary" <"${TMP1}"
	fi
	sed -e "s/${_boundary}/BOUNDARY/g" "${TMP1}" >"${TMP1}.sed"
	assert_file - "${TMP1}.sed" <<-EOF
	Subject: robsd: test: ok
	MIME-Version: 1.0
	Content-Type: multipart/alternative; boundary="BOUNDARY"

	--BOUNDARY
	Content-Type: text/plain; charset=utf-8
	Content-Transfer-Encoding: 8bit

	> stats
	Status: ok

	--BOUNDARY
	Content-Type: text/html; charset=utf-8
	Content-Transfer-Encoding: 8bit

	<html>
	</html>

	--BOUNDARY--
	EOF
fi
