#!/bin/bash
# helper/install.sh runs as root, so what it downloads is used only when it is the file it names by its SHA-256.  Here
# curl is a stand-in that hands out a file of its own for every address, as somebody on the way or at the other end
# could: a script that leaves a mark when anything runs it.
cd "$(dirname "$0")/../.."; Q=$(mktemp -d); trap 'rm -rf "$Q"' EXIT; fail=0
ok_() { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi; }
mkdir $Q/bin $Q/opt $Q/etc
cat > $Q/bin/curl << EOF
#!/bin/sh
echo "\$*" >> $Q/asked
out=; while [ \$# -gt 0 ]; do [ "\$1" = -o ] && out=\$2; shift; done
if [ -n "\$out" ]; then printf 'touch $Q/ran\n' > "\$out"; else printf 'touch $Q/ran\n'; fi
EOF
for c in systemctl journalctl; do printf '#!/bin/sh\necho "%s $*" >> %s/calls\n' $c $Q > $Q/bin/$c; done
chmod +x $Q/bin/*; PATH=$Q/bin:$PATH
its=$(printf 'touch %s/ran\n' $Q | sha256sum | cut -c1-64)

# --- get: one file.  Only the function is taken, from its first line to its own "}": never more of a root installer
fn=$(sed -n '/^get() {$/,/^}$/p' helper/install.sh)
[ -n "$fn" ] && [ "$(printf '%s\n' "$fn" | grep -c '^}$')" = 1 ] || { echo "FAIL helper/install.sh has no get() as this test reads it"; exit 1; }
eval "$fn"
(get $its https://x/a $Q/a) > /dev/null 2>&1 && [ -f $Q/a ] && [ ! -e $Q/a.part ]; ok_ $? "the file named by its checksum: kept"
: > $Q/asked; (get $its https://x/a $Q/a) > /dev/null 2>&1 && [ ! -s $Q/asked ]; ok_ $? "here already: not fetched again"
echo other > $Q/a; (get $its https://x/a $Q/a) > /dev/null 2>&1 && [ "$(sha256sum < $Q/a | cut -c1-64)" = $its ]; ok_ $? "another file by its name here: fetched anew"
(get $(echo $its | tr 0-9a-f 1-9a-f0) https://x/b $Q/b) > $Q/out 2>&1; [ $? = 1 ] && [ ! -e $Q/b ] && [ ! -e $Q/b.part ] && grep -q "https://x/b is not the file" $Q/out
ok_ $? "another file than the one named: deleted, said, and the installer ends"

# --- all of it, as root in a namespace of its own, with empty folders where it installs
if [ -d /etc/systemd/system ] && unshare -rm true 2> /dev/null; then
    rm -f $Q/ran
    unshare -rm sh -c "mount --bind $Q/opt /opt && mount --bind $Q/etc /etc/systemd/system && sh helper/install.sh" > $Q/out 2>&1
    [ $? != 0 ] && grep -q "is not the file" $Q/out && [ ! -e $Q/ran ]; ok_ $? "as root: nothing of a download that is another file runs"
    [ -z "$(ls $Q/etc)" ] && [ ! -e $Q/calls ]; ok_ $? "and no service is installed or started"
else
    echo "helper install: no user namespaces here, the run as root skipped"
fi
exit $fail
