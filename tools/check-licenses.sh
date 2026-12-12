#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The Blueberry Pie OS Authors
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are met:
#
# 1. Redistributions of source code must retain the above copyright notice,
#    this list of conditions and the following disclaimer.
#
# 2. Redistributions in binary form must reproduce the above copyright notice,
#    this list of conditions and the following disclaimer in the documentation
#    and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
# AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
# ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
# LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
# CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
# SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
# INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
# CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
# ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
# POSSIBILITY OF SUCH DAMAGE.
#
# Usage: tools/check-licenses.sh
cd "$(dirname "$0")/.." || exit 1
status=0
bad() {
	echo "$*"
	status=1
}

files=$(find . -path ./.git -prune -o -path ./build -prune -o -path ./debian -prune -o -path ./.github -prune -o -path ./ext -prune -o -path ./piegpu.bundle -prune -o -type f -print | sed 's|^\./||')
n=0
for f in $files; do
	case "$f" in LICENSE|LICENSES/*) continue ;; esac
	[ -f "$f" ] || continue
	n=$((n + 1))
	expr=$(head -n 20 "$f" | sed -n 's/.*SPDX-License-Identifier: *//p' | head -n 1 |
		sed 's|\*/.*||; s|-->.*||; s/[[:space:]]*$//')
	if [ -z "$expr" ]; then
		case "$f" in
		third_party/*/*)
			d=$(echo "$f" | cut -d/ -f1-2)
			expr=$(grep -F "| \`${f#"$d"/}\` |" "$d/VENDOR.md" 2>/dev/null |
				sed -n 's/^| `[^`]*` | \([^|(]*[^ |(]\) ([^|]*no SPDX line[^|]*) |.*/\1/p' |
				head -n 1) ;;
		esac
		if [ -z "$expr" ]; then
			bad "no SPDX-License-Identifier: $f"
			continue
		fi
	fi
	ids=$(echo "$expr" | tr '()' '  ' | tr -s ' ' '\n' | grep -v -x -e '' -e OR -e AND -e WITH -e or -e and -e with)
	for id in $ids; do
		case "$id" in
		GPL-2.0) id=GPL-2.0-only ;;
		GPL-2.0+) id=GPL-2.0-or-later ;;
		GPL-1.0+) id=GPL-1.0-or-later ;;
		APSL*) bad "APSL ($expr): $f"; continue ;;
		esac
		LC_ALL=C grep -qs '[^[:space:]]' "LICENSES/$id.txt" || bad "missing or empty LICENSES/$id.txt ($expr): $f"
	done
	if echo "$expr" | grep -q 'Apache-2\.0'; then
		echo "$expr" | tr -d '()' | sed 's/ OR /\n/g' | grep -qv 'Apache-2\.0' ||
			bad "Apache-2.0 without a GPL-compatible alternative ($expr): $f"
	fi
	case "$f" in
	third_party/*)
		d=$(echo "$f" | cut -d/ -f1-2)
		r=${f#"$d"/}
		case "$r" in VENDOR.md|patches/*) continue ;; esac
		if [ ! -f "$d/VENDOR.md" ]; then
			bad "no $d/VENDOR.md for $f"
		elif ! grep -qF "$r" "$d/VENDOR.md"; then
			bad "not listed in $d/VENDOR.md: $f"
		fi
		;;
	patches/linux/*)
        case "$expr" in
        BSD-2-Clause|'BSD-2-Clause AND GPL-2.0-only'|'BSD-2-Clause AND GPL-2.0-or-later'|'BSD-2-Clause AND MIT'|'BSD-2-Clause AND X11'|'BSD-2-Clause AND HPND-sell-variant') ;;
        *) bad "patch expression is not admitted ($expr): $f" ;;
        esac
        ;;
	*)
		[ "$expr" = BSD-2-Clause ] || bad "ours, but not BSD-2-Clause ($expr): $f"
		;;
	esac
done
python3 tools/update-copyright.py --check-patches || status=1
[ $status -eq 0 ] && echo "licences: $n files, all named"
exit $status
