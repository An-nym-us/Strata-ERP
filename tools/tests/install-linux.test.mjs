// The Linux installer's own functions (ROADMAP 384, 469, 470), run as tools/tests/installers.mjs says.
import assert from 'node:assert/strict'
import { spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { createServer } from 'node:net'
import { join } from 'node:path'
import { after, describe, test } from 'node:test'

import { root } from '../lib.mjs'
import { bash, finished, forBash, linuxInstaller, linuxScript, managerDatabase, withBash, withPython } from './installers.mjs'

const text = readFileSync(linuxScript, 'utf8')
const [, main] = text.split('# ------------------------------ main ------------------------------\n')
const { run, remove } = linuxInstaller()
after(remove)
// A case of bash as it stands here: a backslash is one, and only a brace after a dollar needs one before it.
const script = (parts, ...values) => String.raw(parts, ...values).replaceAll('\\${', '${')
const went = (ran) => assert.equal(ran.status, 0, ran.stdout + ran.stderr)

test('the installer parses, pastes no command together, and stops for a missing firewall before it changes anything', withBash, async () => {
  const checked = await finished(spawn(bash, ['-n', forBash(linuxScript)]))
  assert.equal(checked.status, 0, checked.stderr)
  const code = text.replace(/^\s*#.*$/gmu, '')
  assert.doesNotMatch(code, /\beval\b|\b(ba|da)?sh -c\b|\bxargs\b/u)
  const names = [...text.matchAll(/^(\w+)\(\) \{$/gmu)].map(([, name]) => name)
  assert.deepEqual(names.filter((name, at) => names.indexOf(name) !== at), [], 'of two functions of one name the later is the one that runs')
  assert.match(main, /FIREWALL_SOURCES\[@\]\} > 0 \)\) && ! ufw_is_active; then\n\s+die/u)
  assert.ok(main.indexOf('ufw_is_active') < main.indexOf('invoke_apply_plan'), 'a missing ufw stops the run before anything changed')
})

describe('the functions of install.sh', { concurrency: 4 }, () => {
  const unitOf = (ran) => {
    const unit = {}
    for (const line of ran.read('strata.service').split('\n')) {
      const [, name, value] = /^(\w+)=(.*)$/u.exec(line) || []
      if (name) {
        unit[name] = value
      }
    }
    return unit
  }

  test('the service runs with no capability, limits, and write access to exactly its own folders', withBash, async () => {
    const ran = await run(`
NEWCFG=([data_dir]=/var/lib/strata/data [secrets_dir]=/var/lib/strata/secrets [files_dir]=/var/lib/strata/files/shop [http_port]=8700)
register_strata_service`)
    went(ran)
    const unit = unitOf(ran)
    const wanted = {
      User: 'strata', Group: 'strata', UMask: '0077', NoNewPrivileges: 'true', CapabilityBoundingSet: '', PrivateTmp: 'true', PrivateDevices: 'true',
      ProtectHome: 'true', ProtectSystem: 'strict', ReadWritePaths: '/var/lib/strata/home /var/lib/strata/data /var/lib/strata/secrets /var/lib/strata/files/shop',
      ProtectClock: 'true', ProtectHostname: 'true', ProtectKernelTunables: 'true', ProtectKernelModules: 'true', ProtectKernelLogs: 'true', ProtectControlGroups: 'true',
      ProtectProc: 'invisible', RestrictNamespaces: 'true', RestrictAddressFamilies: 'AF_UNIX AF_INET AF_INET6', RestrictSUIDSGID: 'true', RestrictRealtime: 'true',
      LockPersonality: 'true', RemoveIPC: 'true', MemoryDenyWriteExecute: 'true', SystemCallFilter: '@system-service memfd_create', SystemCallArchitectures: 'native',
      MemoryMax: '75%', TasksMax: '2048', LimitNOFILE: '65536', LimitCORE: '0', IPAddressDeny: 'link-local multicast fd00:ec2::254/128',
    }
    for (const [name, value] of Object.entries(wanted)) {
      assert.equal(unit[name], value, name)
    }
    assert.ok(!('AmbientCapabilities' in unit))
  })

  test('only a port below 1024 brings the one capability to open it, and without a files folder none is named', withBash, async () => {
    const ran = await run(`
NEWCFG=([data_dir]=/var/lib/strata/data [secrets_dir]=/var/lib/strata/secrets [files_dir]= [http_port]=443)
register_strata_service`)
    went(ran)
    const unit = unitOf(ran)
    assert.equal(unit.CapabilityBoundingSet, 'CAP_NET_BIND_SERVICE')
    assert.equal(unit.AmbientCapabilities, 'CAP_NET_BIND_SERVICE')
    assert.equal(unit.ReadWritePaths, '/var/lib/strata/home /var/lib/strata/data /var/lib/strata/secrets')
  })

  test('a folder whose name would open others in the unit is refused', withBash, async () => {
    const ran = await run(`
for path in '/var/lib/strata/a b' '/var/lib/strata/%h' '/var/lib/strata/"x' '/var/lib/strata/x\\y' '/var/lib/strata/é' /etc /var/lib/strata/data /var/lib/strata/files/my-shop_1.v2; do
  ( validate_safe_state_folder "$path" data_dir ) && printf 'TAKEN %s\\n' "$path"
done; true`)
    went(ran)
    const said = ran.stdout.trim().split('\n')
    assert.equal(said.filter((line) => /^REFUSED data_dir may hold only letters/u.test(line)).length, 5, ran.stdout)
    assert.match(said[5], /^REFUSED data_dir must be a dedicated folder/u)
    assert.deepEqual(said.slice(6), ['TAKEN /var/lib/strata/data', 'TAKEN /var/lib/strata/files/my-shop_1.v2'])
  })

  test('the account is a system account without a shell, and one with a shell or another group is not taken', withBash, async () => {
    const ran = await run(`
SHELL_OF=''; GROUPS_OF=strata
getent() {
  if [[ -z $SHELL_OF ]]; then return 2; fi
  case "$*" in 'group strata') printf 'strata:x:990:\\n' ;; passwd*) printf 'strata:x:990:990::/var/lib/strata/home:%s\\n' "$SHELL_OF" ;; esac
}
id() { if [[ -z $SHELL_OF ]]; then return 1; fi; printf '%s\\n' "$GROUPS_OF"; }
ensure_service_account
for SHELL_OF in /usr/sbin/nologin /bin/bash; do ( ensure_service_account ) && printf 'TAKEN %s\\n' "$SHELL_OF"; done
SHELL_OF=/usr/sbin/nologin; GROUPS_OF='strata docker'; ( ensure_service_account ) && printf 'TAKEN docker\\n'; true`)
    went(ran)
    assert.deepEqual(ran.log, ['groupadd --system strata', 'useradd --system --gid strata --home-dir /var/lib/strata/home --no-create-home --shell /usr/sbin/nologin strata'])
    assert.match(ran.stdout, /TAKEN \/usr\/sbin\/nologin\nREFUSED .*\/bin\/bash.*\nREFUSED .*other groups/u)
    assert.doesNotMatch(ran.stdout, /TAKEN (\/bin\/bash|docker)/u)
  })

  test("Strata's Redis user may do nothing but send and hear Strata's messages, on every Redis since 6.0", withBash, async () => {
    const ran = await run(`
for version in 6.0 6.2 7.0 8.10 10.0; do printf 'VERSION %s\\n' "$version"; redis_user_rules strata ABC "$version"; done`)
    went(ran)
    const commands = '-@all +auth +hello +ping +select +publish +subscribe +unsubscribe'
    const rules = ran.stdout.split('VERSION ').slice(1).map((part) => part.trim().split('\n'))
    assert.deepEqual(rules[0], ['6.0', 'user default off', `user strata on #ABC resetkeys ${commands}`])
    for (const [version, off, user] of rules.slice(1)) {
      assert.equal(off, 'user default off', version)
      assert.equal(user, `user strata on #ABC resetkeys resetchannels &strata:* ${commands}`, version)
    }
    // The commands and channels are those the server uses, and no others.
    const sent = readFileSync(join(root, 'src/wire/RedisTalk.cpp'), 'utf8') + readFileSync(join(root, 'src/server/RedisBridge.cpp'), 'utf8')
    for (const [, command] of sent.matchAll(/(?:Ask|Send)\((?:[^()]*\?[^{]*(?:<std::string>)?)?\{"([A-Z]+)"/gu)) {
      assert.match(commands, new RegExp(`\\+${command.toLowerCase()}( |$)`, 'u'), command)
    }
    assert.match(sent, /ChangesChannel = "strata:" \+/u)
  })

  test("Redis' files are finished outside the folder Redis' account writes in, and moved in place", withBash, async () => {
    const ran = await run(`
printf 'port 6379\\n' > "$REDIS_CONFIG"
getent() { printf 'redis:x:991:\\n'; }
mv() { record mv "$@"; command mv "$@"; }
dd() { record dd "$@"; cat "$REDIS_CONFIG"; }
configure_redis_acl strata 'password-of-the-test' 7.0
configure_redis_acl strata 'password-of-the-test' 7.0
cat "$REDIS_CONFIG"; cat "$REDIS_ACL_FILE"; ls "$REDIS_WORK_DIR" "$HERE/redis"`)
    went(ran)
    assert.equal(ran.stdout.match(/^aclfile /gmu).length, 1)
    assert.match(ran.stdout, /^port 6379\n/u)
    assert.match(ran.stdout, /user strata on #[0-9a-f]{64} resetkeys/u)
    assert.doesNotMatch(ran.stdout + ran.log.join('\n'), /password-of-the-test|\+@all/u)
    const touched = ran.log.filter((line) => /^(chown|chmod)/u.test(line))
    assert.equal(touched.length, 6)
    for (const line of touched) {
      assert.match(line, /\/work\/strata-redis\./u)
    }
    assert.ok(ran.log.filter((line) => line.startsWith('mv ')).every((line) => line.startsWith('mv -fT -- ')))
    assert.ok(ran.log.some((line) => line.startsWith('dd ') && line.includes('iflag=nofollow')))
  })

  const hex = (name) => Buffer.from(name, 'utf8').toString('hex')

  test('a database whose name reads as connection settings never reaches pg_dump, and a plain one goes as PGDATABASE', withBash, async () => {
    const good = ['strata', 'my-shop.v2', 'A1', 'a'.repeat(63), 'strata manager strata']
    const bad = ['strata manager other', 'Strata manager strata', 'strata manager strata ', 'making 0123456789ABCDEF', 'making 0123456789abcdef0', 'making ', 'host=evil sslmode=disable', 'postgresql://evil/x', 'a\nb', '-x', 'a b', 'ü', 'x\n', '\u001b[2J', 'a'.repeat(64)]
    const ran = await run(`
printf '#!/usr/bin/env bash\\nprintf "%%s|" "$PGDATABASE" "$@" >> "%s"\\nprintf "\\\\n" >> "%s"\\nfor given; do case $given in --file=*) printf dump > "\${given#--file=}" ;; esac; done\\n' "$HERE/dumps" "$HERE/dumps" > "$HERE/bin/pg_dump"
command chmod 0755 "$HERE/bin/pg_dump"
PATH="$HERE/bin:$PATH"; EXISTING_CONFIG=1
find_psql() { PSQL_BIN=psql; }
NEWCFG=([db_host]=localhost [db_port]=5432 [db_user]=strata [db_password]=password-of-the-test [db_sslmode]=prefer [db_name]= [dbfilter]=%d)
mkdir -p "$BACKUP_DIR"
stat() { printf '0 0 700\\n'; }
run_psql() { printf 'ASKED %s\\n' "$4"; PSQL_OUT=$LISTED; }
LISTED='${[...good, 'making 0123456789abcdef'].map(hex).join('\n')}'
backup_databases 2>/dev/null
for name in ${bad.map((name) => `'${hex(name)}'`).join(' ')} 'not hex' '610062'; do LISTED='${hex('strata')}'$'\\n'"$name"; ( backup_databases ) && printf 'TAKEN %s\\n' "$name"; done
cp "$HERE/dumps" "$HERE/dumped"; LISTED=''; ( backup_databases; printf 'EMPTY %s %s\\n' "$DATABASE_WAS_EMPTY" "\${CHANGE_LOG[-1]}" ); cmp "$HERE/dumps" "$HERE/dumped"
export LC_ALL=en_US.UTF-8
for name in strata _a1 Strata é pg_x host=evil $'a\\n'; do ( validate_database_name "$name" db_name ) && printf 'OWN %s\\n' "$name"; done; true`)
    went(ran)
    const dumps = ran.read('dumps').trim().split('\n')
    assert.deepEqual(dumps.map((line) => line.split('|')[0]), good)
    assert.doesNotMatch(dumps.join('\n'), /dbname|password-of-the-test/u)
    assert.match(ran.stdout, /ASKED SELECT encode\(convert_to\(datname, 'UTF8'\), 'hex'\)/u)
    assert.equal(ran.stdout.match(/^REFUSED A database of .* a name Strata never gives/gmu).length, bad.length)
    assert.equal(ran.stdout.match(/^REFUSED PostgreSQL did not answer/gmu).length, 2)
    assert.match(ran.stdout, /^EMPTY 1 Took no backup/mu, 'many databases may be none yet, and that stops no update')
    assert.ok(!ran.stdout.includes('TAKEN') && !ran.stdout.includes('\u001b'), ran.stdout)
    assert.deepEqual(ran.stdout.match(/^OWN .*$/gmu), ['OWN strata', 'OWN _a1'])
  })

  test('no firewall rule without the switch, one for each port with it, and it is said which port is reachable from where', withBash, async () => {
    const ran = await run(`
for source in Internet 10.0.0.0/33 10.0.0 300.1.1.1 1.2.3.4/ ::1/129 10.0.0.0/8/8 -x 'any to any' ''; do ( validate_firewall_source "$source" ) && printf 'TAKEN %s\\n' "$source"; done
for source in any 10.0.0.0/8 192.168.1.7 fd00::/8 ::1; do validate_firewall_source "$source" && printf 'GOOD %s\\n' "$source"; done
UFW='Status: active'$'\\n''8443/tcp ALLOW 10.0.0.0/8'$'\\n''18443/tcp ALLOW Anywhere'
ufw() { if [[ $1 == status ]]; then printf '%s\\n' "$UFW"; else record ufw "$@"; fi; }
NEWCFG=([http_interface]=0.0.0.0 [http_port]=8443 [acme_directory]=https://ca.example)
allow_through_firewall
record between
FIREWALL_SOURCES=(10.0.0.0/8 any)
allow_through_firewall
record between
FIREWALL_SOURCES=()
printf 'CASE on\\n'; show_network_reach
UFW='Status: inactive'
printf 'CASE off\\n'; show_network_reach
NEWCFG=([http_interface]= [http_port]=)
printf 'CASE local\\n'; show_network_reach
FIREWALL_SOURCES=(any); allow_through_firewall
printf 'CASE end\\n'`)
    went(ran)
    assert.equal(ran.stdout.match(/^REFUSED --allow-firewall-from takes/gmu).length, 10, ran.stdout)
    assert.doesNotMatch(ran.stdout, /TAKEN/u)
    assert.equal(ran.stdout.match(/^GOOD/gmu).length, 5)
    const rules = ['10.0.0.0/8', 'any'].flatMap((from) => ['8443', '80'].map((port) => `ufw allow proto tcp from ${from} to any port ${port} comment Strata\\ Server`))
    assert.deepEqual(ran.log.map((line) => line.trim()), ["between ''", ...rules, "between ''"])
    const said = Object.fromEntries(ran.stdout.split('CASE ').slice(1).map((part) => [part.split('\n')[0], part]))
    assert.match(said.on, /0\.0\.0\.0, port 8443,80[^]*\n8443\/tcp ALLOW 10\.0\.0\.0\/8/u)
    assert.doesNotMatch(said.on, /18443/u)
    assert.match(said.off, /port 8443,80 as reachable from EVERY computer/u)
    assert.match(said.off, /changed no firewall rule/u)
    assert.match(said.local, /this computer only.*127\.0\.0\.1, port 8700/u)
    assert.match(said.local, /WARNING .*no firewall rule was made/u)
  })

  test("the list of what may be loaded holds the release's apps and the operator's own, and is switched with the program", withBash, async () => {
    // Few programs are started: each takes long on a busy Windows. The hashes come from here, and folders and modes are set at once.
    const sum = (content) => createHash('sha256').update(content).digest('hex')
    const release = ['strata', 'libpq.so.5', 'apps/sale.so', 'apps/deep/x.so', 'apps/notes.txt', 'client/index.html']
    const ran = await run(`
is_root_only_path() { record ancestors "$1"; [[ $1 != */others && $1 != */open/pg_restore ]]; }
chown() { if [[ -f \${!#}/apps.allowed ]]; then record chown listed; fi; }
ensure_plain_directory() { :; }
install() { mkdir -p "\${!#}"; }
POSTGRES_ROOT=$HERE/pg; RELEASE_ROOT=$HERE/release
mkdir -p "$POSTGRES_ROOT"/{9,16,17,18}/bin "$HERE/others" "$HERE/open" "$RELEASE_ROOT/apps/deep" "$RELEASE_ROOT/client" "$PROGRAM_DIR/apps"
tools=("$POSTGRES_ROOT/17/bin/pg_dump" {"$POSTGRES_ROOT/9/bin","$POSTGRES_ROOT/16/bin","$HERE/others","$HERE/open"}/{pg_dump,pg_restore})
for made in "\${tools[@]}"; do printf '#!/bin/sh\\n' > "$made"; done; command chmod 0755 "\${tools[@]}"
RELEASE_FILES=(${release.join(' ')})
for rel in "\${RELEASE_FILES[@]}"; do printf '%s' "$rel" > "$RELEASE_ROOT/$rel"; done
${release.map((file) => `RELEASE_HASHES[${file}]=${sum(file)}`).join('; ')}
printf 'old sale' > "$PROGRAM_DIR/apps/sale.so"; printf 'mine' > "$PROGRAM_DIR/apps/mine.so"
OWN=$CONFIG_DIR/apps.allowed; MINE=${sum('mine')}; EXISTING[pg_path]=$POSTGRES_ROOT/16/bin
CASE() { printf 'CASE %s\\n' "$1"; }
CASE unlisted; ( plan_allowed_apps; printf 'went on\\n' ) || true
CASE changed; printf '${sum('other')}  mine.so\\n' > "$OWN"; ( plan_allowed_apps; printf 'went on\\n' ) || true
CASE strange; printf '%s mine.so\\n' "$MINE" > "$OWN"; ( plan_allowed_apps; printf 'went on\\n' ) || true
CASE trusting; printf '' > "$OWN"; ( EXISTING[apps_trust_folder]=True; plan_allowed_apps; printf 'went on\\n' ) || true
printf '# my own\\n\\n%s  mine.so\\n%s *build/mine.so\\r\\n%s  sale.so\\n%s  client/index.html' ${sum('other')} "\${MINE^^}" ${sum('own sale')} "$MINE" > "$OWN"
EXISTING_CONFIG=1; plan_allowed_apps; CASE first; printf '%s\\n' "$CONFIG_DIRTY"; CONFIG_DIRTY=0
mv "$OWN" "$PROGRAM_DIR/apps.allowed"; EXISTING[apps_allowed]=$PROGRAM_DIR/apps.allowed; plan_allowed_apps; CASE same; printf '%s\\n' "$CONFIG_DIRTY"
EXISTING[pg_path]=''; plan_allowed_apps; CASE backups; printf '%s\\n' "$CONFIG_DIRTY"
HAS_SERVICE_ACCOUNT=1; copy_release_to_staging
CASE list; grep -v '^#' "$STAGED_PROGRAM/apps.allowed"
CASE wanted; printf '%s  sale.so\\n%s  mine.so\\n%s  mine.so\\n' ${sum('apps/sale.so')} ${sum('other')} "$MINE"
CASE files; cat "$STAGED_PROGRAM/apps/mine.so" "$STAGED_PROGRAM/apps/sale.so"
CASE kept; printf '%s\\n' "\${CHANGE_LOG[@]}" | grep -c 'Kept the app mine.so'
rm "$PROGRAM_DIR/apps.allowed"; EXISTING[apps_allowed]=''; EXISTING[pg_path]=''
CASE unread; ( new_prepared_configuration; printf 'went on\\n' ) 2>/dev/null || true
CASE settings; printf '# a word of mine\\n[options]\\n' > "$CONFIG_PATH"; new_prepared_configuration; grep -e apps_allowed -e mine "$TEMP_CONFIG" | sed "s#$PROGRAM_DIR#PROGRAM#"
CASE programs; grep pg_path "$TEMP_CONFIG" | sed "s#$POSTGRES_ROOT#PG#"; EXISTING[pg_path]=$POSTGRES_ROOT/9/bin; postgres_programs | sed "s#$POSTGRES_ROOT#PG#"
EXISTING[pg_path]=$HERE/others; postgres_programs | sed "s#$POSTGRES_ROOT#PG#"; EXISTING[pg_path]=$HERE/open; postgres_programs | sed "s#$POSTGRES_ROOT#PG#"; EXISTING[pg_path]=9/bin; (cd "$POSTGRES_ROOT"; postgres_programs) | sed "s#$POSTGRES_ROOT#PG#"
CASE none; STAGED_PROGRAM=''; EXISTING=(); CFG_BUILT=0; EXISTING_CONFIG=0; new_prepared_configuration; grep -c apps_allowed "$TEMP_CONFIG" || true
CASE there; printf '' > "$PROGRAM_DIR/apps.allowed"; CFG_BUILT=0; new_prepared_configuration; grep -c "apps_allowed = $PROGRAM_DIR/apps.allowed" "$TEMP_CONFIG"`)
    went(ran)
    const said = Object.fromEntries(ran.stdout.split('CASE ').slice(1).map((part) => [part.split('\n')[0], part.slice(part.indexOf('\n') + 1)]))
    assert.match(said.unlisted, /^REFUSED The new release does not bring this app.*mine\.so.*add this line to \S+\/etc\/apps\.allowed: [0-9a-f]{64}/u)
    assert.match(said.changed, /^REFUSED The new release does not bring this app/u)
    assert.match(said.strange, /^REFUSED Each line of/u)
    assert.match(said.trusting, /^REFUSED apps_trust_folder/u)
    assert.equal(said.same, '0\n')
    assert.equal(said.first, '1\n')
    assert.equal(said.backups, '1\n')
    assert.equal(said.programs, 'pg_path = PG/16/bin\nPG/9/binPG/16/binPG/16/binPG/16/bin')
    assert.equal(said.list, said.wanted)
    assert.equal(said.files, 'mineapps/sale.so')
    assert.match(said.unread, /^REFUSED Could not read the present settings: \S+\/etc\/strata\.conf\n$/u)
    assert.equal(said.settings, '# a word of mine\napps_allowed = PROGRAM/apps.allowed\n')
    assert.equal(said.kept, '1\n')
    assert.equal(said.none, '0\n')
    assert.equal(said.there, '1\n')
    assert.ok(ran.log.some((line) => /^ancestors \S+\/etc\/apps\.allowed$/u.test(line)), 'only root may write the list')
    assert.ok(ran.log.includes('chown listed'), 'the list is there when the program is given its owner and mode')
    assert.match(main, /if \(\( DO_STRATA \)\); then plan_allowed_apps; fi/u)
  })

  test("a Redis that lets Strata's user do more than it needs is not gone on with", withBash, async () => {
    const ran = await run(`
apt_update_once() { :; }; apt-cache() { printf 'Candidate: 7.0\\n'; }; apt-get() { :; }; systemctl() { :; }
redis-server() { printf 'Redis server v=7.0.15 sha=0\\n'; }
configure_redis_acl() { record acl "$1" "$3"; }
redis-cli() { local last="\${*: -2}"; case $last in *ping) printf 'PONG\\n';; *x) printf '0\\n';; *DBSIZE) printf '%s\\n' "$ANSWER";; esac; }
REDIS_INSTALL=1; REDIS_USER=strata; REDIS_PASSWORD=password-of-the-test; REDIS_URL=redis://127.0.0.1:6379/0
ANSWER='NOPERM this user has no permissions to run the dbsize command'; ( invoke_redis_step; printf 'went on\\n' ) || true
printf 'CASE open\\n'; ANSWER=0; ( invoke_redis_step; printf 'went on\\n' ) || true`)
    went(ran)
    const [good, open] = ran.stdout.split('CASE open\n')
    assert.match(good, /went on/u)
    assert.match(open, /^REFUSED The generated Redis ACL user may run commands Strata does not need/u)
    assert.ok(ran.log.some((line) => line.trim() === 'acl strata 7.0'), ran.log.join('\n'))
  })

  test('the service is stopped, then nothing it runs may be changed by others, then it starts; the upgrade gets no terminal', withBash, async () => {
    const ran = await run(`
for step in validate_plan_mount_folders ensure_service_account validate_safe_state_folder validate_distinct_state_folders initialize_state_folders protect_config_file \\
  copy_release_to_staging backup_databases leave_mark stop_strata_service switch_program_files register_strata_service start_strata_service assert_port_free set_administrator_password assert_program_root_only assert_data_of_service allow_through_firewall; do
  source /dev/stdin <<< "$step() { printf '$step\\n' >> \\"\\$LOG\\"; }"
done
setsid() { cat > /dev/null; record setsid "$@"; } # reads what it is given, as Strata does: one that ends sooner breaks the pipe
UPDATE=1; EXISTING_CONFIG=1; EXISTING_SERVICE=1; SERVICE_SHOULD_RUN=1; SERVICE_SHOULD_ENABLE=1; DO_STRATA=1; DO_SERVICE=1; HAS_SERVICE_ACCOUNT=1; UPGRADE_APPS=sale; STATE_ROOT=$HERE
printf '#!/bin/sh\\n' > "$PROGRAM_DIR/strata"; command chmod 0755 "$PROGRAM_DIR/strata"
invoke_apply_plan
printf 'first\\n' >> "$LOG"
EXISTING_SERVICE=0; EXISTING_CONFIG=0; UPDATE=0; UPGRADE_APPS=''
invoke_apply_plan`)
    went(ran)
    const at = (name) => ran.log.findIndex((line) => line.startsWith(name))
    assert.ok(at('stop_strata_service') >= 0 && at('stop_strata_service') < at('initialize_state_folders'), ran.log.join('\n'))
    assert.ok(at('leave_mark') >= 0 && at('leave_mark') < at('stop_strata_service'), 'a power cut after the stop is known too')
    assert.ok(at('initialize_state_folders') < at('backup_databases') && at('backup_databases') < at('switch_program_files'))
    assert.ok(at('switch_program_files') < at('assert_program_root_only'))
    assert.ok(at('assert_program_root_only') < at('register_strata_service'))
    assert.ok(at('register_strata_service') < at('setsid --wait runuser -u strata -- '))
    assert.ok(at('assert_port_free') > at('register_strata_service') && at('assert_port_free') < at('setsid'), 'a port that is taken is no migration')
    assert.ok(at('setsid') < at('set_administrator_password') && at('set_administrator_password') < at('start_strata_service'), 'nobody meets a server whose administrator has no password')
    assert.ok(at('start_strata_service') < at('allow_through_firewall') && at('allow_through_firewall') < at('first'), 'the firewall comes last, when all went well')
    const first = ran.log.slice(at('first'))
    assert.ok(!ran.log.slice(0, at('first')).includes('assert_data_of_service'))
    assert.ok(first.includes('backup_databases') && first.indexOf('backup_databases') < first.indexOf('start_strata_service'), 'a first run may be given a database with data')
    assert.ok(first.includes('assert_data_of_service') && first.indexOf('assert_data_of_service') < first.indexOf('register_strata_service'), first.join('\n'))
  })

  test("the master password is sealed as the service's account, and nothing else that account writes is taken", withBash, async () => {
    const ran = await run(`
SEAL='$argon2id$v=19$m=19456,t=2,p=1$c2FsdA$aGFzaA'; ADDED=''; FOUND=''; HAS_SERVICE_ACCOUNT=1; NEW_ADMIN_PASSWORD=password-of-the-test
NEWCFG=([data_dir]=$HERE/data)
find() { printf '%s' "$FOUND"; }
setsid() { record setsid "$@"; cat > "$HERE/typed"; printf '# mine\\n[options]\\ndb_name = shop\\nadmin_passwd = %s\\n%s' "$SEAL" "$ADDED" > "\${!#}"; return "\${FAILS:-0}"; }
seal() { printf '# mine\\n[options]\\ndb_name = shop\\n' > "$HERE/new.conf"; seal_master_password /opt/strata/program/strata "$HERE/new.conf"; }
dd() { cat "\${1#if=}"; }
seal; cat "$HERE/new.conf"; ls "$CONFIG_DIR"
printf 'CASE added\\n'; ( ADDED='addons_path = /tmp/evil'; seal ) || true; grep -c evil "$HERE/new.conf" || true
printf 'CASE second\\n'; ( ADDED='admin_passwd = x'; seal ) || true
printf 'CASE plain\\n'; ( SEAL=word; seal ) || true
printf 'CASE failed\\n'; ( FAILS=1; seal ) || true
printf 'CASE foreign\\n'; ( FOUND=$HERE/data/passing$'\\e[2J'; seal ) || true`)
    went(ran)
    const [good, added, second, plain, failed, foreign] = ran.stdout.split(/CASE \w+\n/u)
    assert.equal(good, '# mine\n[options]\ndb_name = shop\nadmin_passwd = $argon2id$v=19$m=19456,t=2,p=1$c2FsdA$aGFzaA\n')
    assert.match(added, /^REFUSED Other settings changed.*\n0\n$/u)
    assert.match(second, /^REFUSED .*one sealed password/u)
    assert.match(plain, /^REFUSED .*one sealed password/u)
    assert.match(failed, /^REFUSED strata master-password failed/u)
    assert.match(foreign, /^REFUSED This belongs to another account than strata.*data\/passing\\E\[2J/u, 'a name cannot steer the terminal')
    const call = ran.log.find((line) => line.startsWith('setsid'))
    assert.match(call, /^setsid --wait runuser -u strata -- env HOME=\S+ \/opt\/strata\/program\/strata master-password -c \S+\/etc\/sealing\.\w+\/strata\.conf$/u)
    assert.doesNotMatch(ran.log.join('\n'), /password-of-the-test/u)
    assert.equal(ran.read('typed'), 'password-of-the-test\npassword-of-the-test\n')
    assert.ok(ran.log.some((line) => /^chown -h strata:strata -- \S+strata\.conf \S+sealing\.\w+$/u.test(line)))
    assert.ok(ran.log.some((line) => /^chown -h root:root -- \S+sealing\.\w+$/u.test(line)))
  })

  test('a program folder with one entry others may change is refused', withBash, async () => {
    const ran = await run(`
find() { record find "$@"; printf '%s' "$FOUND"; return "\${FAILS:-0}"; }
mkdir -p "$HERE/way/in"
stat() { local path="\${!#}"; if [[ $path == */way ]]; then printf '%s\\n' "$WAY"; else printf '0 755\\n'; fi; }
for WAY in '0 755' '1000 755' '0 775' '0 757'; do if is_root_only_path "$HERE/way/in"; then printf 'yes '; else printf 'no '; fi; done
if is_root_only_path "$HERE/away"; then printf 'yes\\n'; else printf 'no\\n'; fi
( validate_root_only_ancestors "$HERE/away" 'The way' ) || true
is_root_only_path() { [[ $1 != "$OPEN" ]]; }
for OPEN in "$PROGRAM_DIR" "$CONFIG_DIR"; do ( FOUND=''; assert_program_root_only ) || true; done; OPEN=''
: > "$LOG"; FOUND=''; assert_program_root_only
FOUND=/opt/strata/program/apps/stock.so; ( assert_program_root_only ) || true
FOUND=''; FAILS=1; ( assert_program_root_only ) || true`)
    went(ran)
    assert.match(ran.stdout, /^yes no no no no\nREFUSED The way path does not exist: .*\nREFUSED The program folder .*\nREFUSED The settings folder .*\nREFUSED .*others can change this: \/opt\/strata\/program\/apps\/stock\.so\nREFUSED Could not look through/u)
    assert.match(ran.log[0], /opt\/program \S+\/etc .*-uid 0 -o -perm \/022/u)
  })

  test('a new database is asked for with Unicode capitals from PostgreSQL 17, its names quoted', withBash, async () => {
    const ran = await run(`
quote_identifier 'a"b'
for version in 160009 170000 190000 x; do new_database_sql "$REPLY_VALUE" '"strata"' "$version"; printf '\\n'; done`)
    went(ran)
    const plain = `CREATE DATABASE "a""b" OWNER "strata" ENCODING 'UTF8' TEMPLATE template0`
    const told = `${plain} LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8';`
    assert.deepEqual(ran.stdout.trimEnd().split('\n'), [`${plain};`, told, told, `${plain};`])
  })

  test('an update says so when the settings of before have no limit on memory, and offers the limit that suits the computer', withBash, async () => {
    const ran = await run(`
read_configuration_step() { :; }; ask_secret_value() { REPLY_VALUE=''; }
ask_yes_no() { ANSWER=0; }; warn() { printf 'WARNED %s\\n' "$1"; }
ask_text() { if (( ++ASKED > 50 )); then exit 9; fi; if [[ $1 == limit_memory* ]]; then printf 'SHOWN [%s] %s %s\\n' "$2" "$3" "$4"; fi; REPLY_VALUE=$2; if [[ -n $TYPED && $1 == limit_memory* ]]; then REPLY_VALUE=$TYPED; fi; }
EXISTING_CONFIG=1; UPDATE=1; TYPED=''; ASKED=0
for limit in 0 00 7 ''; do
  EXISTING[limit_memory_mb]=$limit; printf 'NOW %s\\n' "$limit"; read_configuration_choice; read_operation_answers; printf 'KEPT [%s]\\n' "\${NEWCFG[limit_memory_mb]}"
done
TYPED=0; read_operation_answers; printf 'KEPT [%s]\\n' "\${NEWCFG[limit_memory_mb]}"`)
    went(ran)
    const said = ran.stdout.replace(/(WARNED limit_memory_mb is 0) .* leave it blank.*/gu, '$1').trim().split('\n')
    const without = ['WARNED limit_memory_mb is 0', 'SHOWN [] 1 1', 'KEPT []']
    assert.deepEqual(said, ['NOW 0', ...without, 'NOW 00', ...without, 'NOW 7', 'SHOWN [7] 1 1', 'KEPT [7]', 'NOW ', 'SHOWN [] 1 1', 'KEPT []', 'SHOWN [] 1 1', 'KEPT [0]'])
  })

  test("the administrator's password is asked for where a server with one database starts, reaches Strata as the service's account and stands nowhere", withBash, async () => {
    const ran = await run(`
ask_yes_no() { printf 'ASKED %s\\n' "$2"; ANSWER=$2; }; ask_new_secret() { printf 'LEAST %s\\n' "$2"; REPLY_VALUE='pass word-ü 1'; }
setsid() { record setsid "$@"; cat > "$HERE/typed"; printf 'the reason'; return "$FAILS"; }
warn() { printf 'WARNED %s\\n' "$1"; }; FAILS=0; STATE_ROOT=$HERE; HAS_SERVICE_ACCOUNT=1
command() { if [[ "$*" == '-v psql' ]]; then printf psql; else builtin command "$@"; fi; }
run_psql() { PSQL_OUT=$SAYS; [[ -n $SAYS ]]; }; EXISTING[db_name]=shop; EXISTING[db_user]=strata; SAYS=t
SERVICE_SHOULD_RUN=0; read_administrator_password
SERVICE_SHOULD_RUN=1; EXISTING[dbfilter]=%d; read_administrator_password; EXISTING[dbfilter]=''
EXISTING_SERVICE=1; SAYS=''; read_administrator_password; SAYS=f; read_administrator_password; set_administrator_password; printf 'NONE [%s]\\n' "$(cat "$LOG" 2>/dev/null)"
EXISTING_SERVICE=0; read_administrator_password; set_administrator_password; printf 'DID %s %s [%s] %s\\n' "$ADMINISTRATOR_PASSWORD_SET" "$MIGRATION_MAY_HAVE_RUN" "$ADMINISTRATOR_PASSWORD" "$(cat "$HERE/typed")"
show_first_login; print_changes
MIGRATION_MAY_HAVE_RUN=0; DATABASE_WAS_EMPTY=1; ADMINISTRATOR_PASSWORD_SET=0; FAILS=1; read_administrator_password; set_administrator_password; printf 'FAILED %s %s\\n' "$ADMINISTRATOR_PASSWORD_SET" "$MIGRATION_MAY_HAVE_RUN"
sudo() { :; }; show_first_login; HAS_SERVICE_ACCOUNT=0; show_first_login; EXISTING[dbfilter]=%d; EXISTING[data_dir]=/srv/d; show_first_login
EXISTING[dbfilter]=''; EXISTING_SERVICE=1; SAYS=t; read_administrator_password; SAYS=''; DO_POSTGRES=1; read_administrator_password`)
    went(ran)
    const said = ran.stdout
    assert.match(said, /^ASKED 0\nASKED 0\nNONE \[\]\nASKED 1\nLEAST 12\nDID 1 1 \[\] pass word-ü 1\n\nLog in as admin with the password you gave\./u)
    assert.match(said, /- Set the password of Strata's administrator/u)
    assert.match(said, /WARNED The password of Strata's administrator was not set: the reason\nFAILED 0 0\n/u)
    assert.match(said, /\n {2}sudo -u strata \S+\/program\/strata passwd admin -c \S+strata\.conf\n/u)
    assert.match(said, /\n {2}\/\S+\/program\/strata passwd admin -c /u)
    assert.match(said, /\n {2}cat \/srv\/d\/database-manager\.txt\nStrata's administrator has no password of their own yet\.\nASKED 1\nLEAST 12\nStrata's [^\n]*\nASKED 1\nLEAST 12\n$/u)
    assert.deepEqual(ran.log.map((line) => line.replace(/HOME=\S+/u, 'HOME').replace(/-c \S+/u, '-c').replace(/ \S+\/program\//u, ' ')), Array(2).fill('setsid --wait runuser -u strata -- env HOME strata passwd admin -c'))
  })

  test('a release is taken when every file is root\'s and in its list, an empty one too, and each fault in it is refused', withBash, async () => {
    const ran = await run(script`
R=$HERE/release; mkdir -p "$R/apps/deep" "$R/client/dist"
for file in strata libssl.so.3 libpq.so apps/sale.so apps/deep/x.txt client/dist/index.html README.md; do printf '%s' "$file" > "$R/$file"; done
: > "$R/client/dist/empty.css"
sums() { (cd "$R"; command sha256sum strata libssl.so.3 libpq.so apps/sale.so apps/deep/x.txt client/dist/index.html client/dist/empty.css) | sed 's/ \*/  /'; }
is_root_only_path() { REPLY_VALUE='path is open'; [[ -z $OPEN ]]; }
stat() { local file="\${!#}"; if [[ $file == */\${ODD:-nothing} ]]; then printf '%s\n' "$OWNED"; else printf '0 755 1\n'; fi; }
OPEN=''; sums > "$HERE/whole"; cp "$HERE/whole" "$R/strata.sha256"; get_release_layout "$R/"
printf '%s %s %s\n' "$RELEASE_CLIENT_REL" "\${#RELEASE_FILES[@]}" "\${RELEASE_HASHES[apps/sale.so]}"; sed -n 4p "$HERE/whole"
CASE() { printf 'CASE %s\n' "$1"; shift; ( "$@"; get_release_layout "$R"; printf 'TAKEN\n' ) || true; cp "$HERE/whole" "$R/strata.sha256"; }
with() { local line; for line in "$@"; do printf -v "\${line%%=*}" '%s' "\${line#*=}"; done; }
list() { sed "$1" "$HERE/whole" > "$R/strata.sha256"; }
CASE open with OPEN=1
CASE owner with ODD=apps/sale.so OWNED='1000 755 1'
CASE group with ODD=client OWNED='0 775 5'
CASE names with ODD=strata OWNED='0 755 2'
CASE folders with ODD=apps OWNED='0 755 4'
CASE unlisted list 4d
CASE twice list '4p'
CASE extra list '4{p;s/apps.sale.so/README.md/}'
CASE away list '4s/apps/..\/apps/'
CASE changed list '4s/^[0-9a-f]\{4\}/0000/'
CASE strange list '4s/  / /'
CASE relative list 's/  /  .\//'
command rm "$R/client/dist/index.html"; CASE client true
command rm "$R/strata"; CASE program true`)
    went(ran)
    const [good, ...cases] = ran.stdout.split('CASE ')
    const [counted, hash] = good.trim().split('\n')
    assert.equal(counted, `client/dist 7 ${hash.split(' ')[0]}`)
    const said = Object.fromEntries(cases.map((part) => [part.split('\n')[0], part.slice(part.indexOf('\n') + 1)]))
    const wanted = {
      open: /run anything.*path is open.*sudo cp -r/u, owner: /must be owned by root: .*sale\.so/u, group: /not be writable by group or other: .*client/u, names: /2 hard links/u, folders: /^TAKEN/u,
      unlisted: /does not list apps\/sale\.so/u, twice: /names apps\/sale\.so twice/u, extra: /lists README\.md, which is not copied/u, away: /invalid relative path/u, changed: /does not match its SHA-256/u,
      strange: /Each line of/u, relative: /^TAKEN/u, client: /neither client/u, program: /has no strata/u,
    }
    for (const [name, words] of Object.entries(wanted)) {
      assert.match(said[name], words, name)
    }
  })

  test("a release's program is tried before anything is changed, and the libraries it lacks are named", withBash, async () => {
    const ran = await run(script`
runuser() { return 1; }
program() { printf '#!/bin/sh\n%s\n' "$1" > "$HERE/strata"; command chmod 0755 "$HERE/strata"; }
CASE() { printf 'CASE %s\n' "$1"; ( assert_release_runs "$HERE/strata"; printf 'WORKS %s\n' "$TRIAL_DIR" ) || true; }
program 'if [ "$1" = config ]; then echo "# apps_allowed = apps.allowed" > "$2"; else cat > '"$HERE"'/typed; echo "$@" > '"$HERE"'/given; fi'; CASE good
program 'if [ "$1" = config ]; then echo "# apps = apps" > "$2"; fi'; CASE old
program 'echo "libcrypto.so.3: version OPENSSL_3.2.0 not found"; exit 1'; CASE openssl
program 'if [ "$1" = config ]; then echo "# apps_allowed" > "$2"; else echo "no Argon2"; exit 1; fi'; CASE argon
ldd() { printf '\tlinux-vdso.so.1 (0x1)\n%s\tlibc.so.6 => /lib/libc.so.6 (0x2)\n' "$LACKS"; }
CASE() { printf 'CASE %s\n' "$1"; ( plan_library_packages "$HERE/strata"; printf 'PACKAGES %s\n' "\${PACKAGES[*]}" ) || true; }
LACKS=''; CASE none
LACKS=$'\tlibpq.so.5 => not found\n\tlibicuuc.so.78 => not found\n\tlibicui18n.so.78 => not found\n'; CASE fresh
LACKS=$'\tlibodd.so.1 => not found\n'; CASE odd
get_release_layout() { RELEASE_ROOT=$HERE; }; assert_release_runs() { record tried "$1"; }
LACKS=$'\tlibpq.so.5 => not found\n'
printf 'CASE no\n'; ( check_release x <<< n ) || true
printf 'CASE yes\n'; check_release x <<< ''; printf '%s\n' "\${CHANGE_LOG[@]}"`)
    went(ran)
    const said = Object.fromEntries(ran.stdout.split('CASE ').slice(1).map((part) => [part.split('\n')[0], part.slice(part.indexOf('\n') + 1)]))
    assert.equal(said.good, 'WORKS \n', 'its folder is gone')
    assert.equal(ran.read('typed'), 'a-password-for-the-trial\na-password-for-the-trial\n')
    assert.match(ran.read('given'), /^master-password -c \S+trial\.conf\n$/u)
    assert.match(said.old, /^REFUSED This release does not know apps_allowed/u)
    assert.match(said.openssl, /^REFUSED .*OpenSSL 3\.2 or newer.*It said: libcrypto\.so\.3: version OPENSSL_3\.2\.0 not found/u)
    assert.match(said.argon, /^REFUSED .*It said: no Argon2/u)
    assert.equal(said.none, 'PACKAGES \n')
    assert.equal(said.fresh, 'PACKAGES libicu78 libpq5\n')
    assert.match(said.odd, /^REFUSED .*libodd\.so\.1.*beside the program/u)
    assert.match(said.no, /^REFUSED .*nothing was changed/u)
    assert.match(said.yes, /Installed libpq5 with apt/u)
    assert.deepEqual(ran.log.filter((line) => /apt-get install|tried/u.test(line)).map((line) => line.replace(/ \S*\/case-\d+/u, ' HERE')), ['apt-get install -y --no-install-recommends libpq5', 'tried HERE/strata'])
  })

  test('what a run is, and whether the service was serving, is decided by what is there', withBash, async () => {
    const ran = await run(script`
for facts in '0 0 0 0 0' '0 0 0 1 0' '0 0 0 0 1' '1 0 0 0 0' '0 1 0 1 1' '0 0 1 0 0'; do run_kind $facts; printf ' '; done; printf '\n'
for state in active activating reloading failed inactive deactivating maintenance ''; do if unit_was_serving "$state"; then printf 'yes '; else printf 'no '; fi; done`)
    went(ran)
    assert.equal(ran.stdout, 'first again again update update update \nyes yes yes yes no no no no ')
  })

  test('a service is switched off and stopped whatever state it is in, and comes back only when it may', withBash, async () => {
    const ran = await run(script`
STATE=activating
systemctl() { record systemctl "$@"; case "$1" in show) printf '%s\n' "$STATE";; stop) STATE=inactive;; esac; }
: > "$UNIT_PATH"; STATE_ROOT=$HERE/none; getent() { return 2; }
find_existing_installation; printf '%s %s %s\n' "$RUN_KIND" "$SERVICE_WAS_RUNNING" "$SERVICE_WAS_ENABLED"
: > "$LOG"; stop_strata_service; grep -v show "$LOG"
CASE() { printf 'CASE\n'; SERVICE_WAS_RUNNING=$1; SERVICE_WAS_ENABLED=$2; MIGRATION_MAY_HAVE_RUN=$3; : > "$LOG"; rollback_old_service "$4" 2>&1; cat "$LOG"; }
CASE 1 1 0 0; CASE 0 1 0 0; CASE 0 0 0 0; CASE 1 1 1 0; CASE 1 1 0 1
STATE=active; systemctl() { if [[ $1 == show ]]; then printf 'active\n'; fi; }; printf 'CASE\n'; stop_strata_service`)
    assert.equal(ran.status, 9)
    const [found, both, stopped, neither, migrated, failed, stuck] = ran.stdout.split('CASE\n')
    assert.equal(found, 'update 1 1\nsystemctl disable strata.service\nsystemctl stop strata.service\n', 'a server systemd tries to start again and again was running')
    assert.equal(both.match(/systemctl .*/gu).join(), 'systemctl enable strata.service,systemctl start strata.service')
    assert.equal(stopped.match(/systemctl .*/gu).join(), 'systemctl enable strata.service')
    assert.doesNotMatch(neither, /systemctl/u)
    assert.match(migrated, /^WARNING .*NOT started.*stays switched off.*Run this installer again.*systemctl enable --now strata\.service\n$/u)
    assert.match(failed, /^WARNING .*incomplete.*\n$/u)
    assert.match(stuck, /^REFUSED .*did not stop/u)
  })

  test('a first install that failed keeps the account its folders belong to, and the next run goes on with both', withBash, async () => {
    const ran = await run(script`
THERE=0; OWNER=0
getent() { if (( ! THERE )); then return 2; fi; case "$*" in 'group strata') printf 'strata:x:990:\n' ;; passwd*) printf 'strata:x:991:990::/x:/usr/sbin/nologin\n' ;; esac; }
id() { if (( ! THERE )); then return 1; fi; printf 'strata\n'; }
stat() { if [[ "\${!#}" == */data ]]; then printf '991 990 750\n'; else printf '0 990 750\n'; fi; }
STATE_ROOT=$HERE/state; mkdir -p "$STATE_ROOT/data"
run_once() { TRANSACTION=1; ensure_service_account; validate_safe_state_folder "$STATE_ROOT/data" data_dir; }
ensure_service_account; THERE=1
mkdir -p "$PROGRAM_DIR"; printf 'new' > "$PROGRAM_DIR/strata"; PROGRAM_SWITCH=1; SERVICE_REGISTERED_THIS_RUN=1; SERVICE_TOUCHED=1; : > "$UNIT_PATH"
CONFIG_APPLIED=1; printf 'x' > "$CONFIG_PATH"
rollback_runtime 2>&1
ls "$PROGRAM_PARENT" "$CONFIG_DIR"; [[ ! -e $UNIT_PATH ]]
find_existing_installation; printf 'KIND %s\n' "$RUN_KIND"; run_once; printf 'went on\n'
THERE=0; ( validate_safe_state_folder "$STATE_ROOT/data" data_dir ) || true`)
    went(ran)
    assert.match(ran.stdout, /account strata stays/u)
    assert.doesNotMatch(ran.stdout, /INCOMPLETE/u)
    assert.match(ran.stdout, /program\.failed/u)
    assert.match(ran.stdout, /KIND again\nwent on\nREFUSED data_dir must be owned by root or strata/u)
    assert.doesNotMatch(ran.log.join('\n'), /userdel|groupdel/u)
    assert.doesNotMatch(text, /userdel|groupdel/u)
  })

  test('a failure inside a subshell is undone once, by the installer itself', withBash, async () => {
    const ran = await run(script`
source /dev/stdin <<< "$(sed -n '/^finish_failure() {/,/^}/p' "$1/installer.sh")"
trap on_error ERR
rollback_runtime() { printf 'rolled back\n'; }
TRANSACTION=1
answer=$(printf 'a'; die 'a reason'; printf 'b')
printf 'went on\n'`)
    assert.equal(ran.status, 1)
    assert.equal(ran.stdout, 'rolled back\n')
    assert.match(ran.stderr, /^a reason\n\nInstaller stopped: a command failed/u)
  })

  test('settings come back as they were written, whatever letters and signs are in them, and the administrator\'s own lines stay', withBash, async () => {
    const ran = await run(script`
ODD='p"a'"'"'s;s #1 % $HOME = : é\n*'
NEWCFG=([db_password]=$ODD [data_dir]='/srv/a b/é' [acme_names]=c.example [http_port]=8700 [redis_url]='')
build_config_file '' "$CONFIG_PATH"; sed -n 1,3p "$CONFIG_PATH"; read_existing_config
for key in "\${!NEWCFG[@]}"; do if [[ \${EXISTING[$key]-} != "\${NEWCFG[$key]}" ]]; then printf 'LOST %s\n' "$key"; fi; done; printf '%s\n' "\${#EXISTING[@]}"
OLD=$'\xef\xbb\xbf; mine\n [other]\n[options]\r\nhttp_port = 1\r\nmine = x # y\nacme_names = a.example,\n  b.example\n # said\n\tc.example\nfiles_dir = False\nhttps = False\nlist_db = None\n\nredis_url = redis://localhost\nadmin_passwd = $argon2id$x\n[last]\nhttp_port = 5\n'
printf '%s' "$OLD" > "$CONFIG_PATH"; read_existing_config
for key in http_port mine acme_names files_dir https list_db admin_passwd; do printf '%s=%s|' "$key" "$(existing_value "$key" none)"; done; printf '\n'
printf '%s' "$OLD" > "$HERE/old"; updated_config_lines "$OLD" > "$HERE/new"; updated_config_lines "$(cat "$HERE/new")" | cmp - "$HERE/new"; cat "$HERE/new"
printf 'CASE\n'; NEWCFG=([http_port]=2); updated_config_lines $'[other]\nx = 1'
printf 'CASE\n'; NEWCFG=([redis_url]=redis://localhost:6379 [redis_user]=me); updated_config_lines $'[options]\nredis_url = a\n redis_user = b\nredis_password = c\n'`)
    went(ran)
    const [first, bare, redis] = ran.stdout.split('CASE\n')
    const lines = first.split('\n')
    assert.deepEqual(lines.slice(2, 4), ['[options]', '4'])
    assert.equal(lines[4], 'http_port=1|mine=x # y|acme_names=a.example,b.examplec.example|files_dir=|https=False|list_db=|admin_passwd=$argon2id$x|')
    assert.deepEqual(lines.slice(5).map((line) => line.replace(/^\ufeff|\r$/gu, '')), ['; mine', ' [other]', '[options]', 'http_port = 8700', 'mine = x # y', 'acme_names = c.example', ' # said', 'files_dir = False', 'https = False', 'list_db = None', '',
      'admin_passwd = $argon2id$x', '[last]', 'http_port = 5', ''].flatMap((line) => (line === ' # said' ? ['db_password = p"a\'s;s #1 % $HOME = : é\\n*', 'data_dir = /srv/a b/é', line] : [line])))
    assert.equal(bare, '[other]\nx = 1\n[options]\nhttp_port = 2\n')
    assert.equal(redis, '[options]\nredis_url = redis://localhost:6379\nredis_password = \nredis_user = me\nredis_ca_file = \n')
  })

  test('a folder that still holds files is not left behind, and a blank files folder stays blank', withBash, async () => {
    const ran = await run(script`
STATE_ROOT=$HERE/state; mkdir -p "$STATE_ROOT/data/filestore/shop" "$STATE_ROOT/secrets"
validate_safe_state_folder() { :; }
EXISTING_CONFIG=1; EXISTING=([db_name]=shop [files_dir]='')
ask() { ( read_folder_answers <<< "$1"; printf '%s|%s|%s\n' "\${NEWCFG[data_dir]}" "\${NEWCFG[files_dir]}" "\${NEWCFG[secrets_dir]}" ) 2>&1 | sed "s#$STATE_ROOT##g" || true; }
ask $'\n\n'; ask $'\n'"$STATE_ROOT/files"$'\n'
printf 1 > "$STATE_ROOT/data/filestore/shop/1"; printf 1 > "$STATE_ROOT/secrets/key"
ask $'\n'"$STATE_ROOT/files"$'\n'; ask "$STATE_ROOT/other"$'\n\n'; ask $'\n\n'"$STATE_ROOT/keys"; ask $'\n'"$STATE_ROOT/data/filestore/shop/"$'\n'
EXISTING_CONFIG=0; ask $'\n\n'"$STATE_ROOT/keys"
EXISTING_CONFIG=1; EXISTING[files_dir]=$STATE_ROOT/data/filestore/shop; ask $'\n-\n'
DB_FILTER=%d; EXISTING[files_dir]=''; ask $'\n'`)
    went(ran)
    const said = ran.stdout.trim().split('\n')
    assert.equal(said[0], '/data||/secrets')
    assert.equal(said[1], '/data|/files|/secrets')
    assert.match(said[2], /^REFUSED The files folder .*moves no data/u)
    assert.match(said[3], /^REFUSED The data folder .*moves no data/u)
    assert.match(said[4], /^REFUSED The secrets folder .*moves no data/u)
    assert.equal(said[5], '/data|/data/filestore/shop/|/secrets')
    assert.deepEqual(said.slice(6, 8), ['/data||/keys', '/data||/secrets'])
    assert.match(said[8], /^files_dir is left blank/u)
  })

  test('a certificate the service could not read is refused before anything is switched, and so is a key others may read', withBash, async () => {
    const ran = await run(script`
printf x > "$HERE/cert.pem"; readlink() { printf '%s\n' "$REAL"; }; stat() { printf '%s\n' "$MODE"; }
HOMES=/home; for REAL in /etc/strata/c.pem "$HOMES/me/c.pem" /root/c.pem /run/user/1/c.pem /tmp/c.pem /homes/c.pem; do ( assert_certificate_place "$HERE/cert.pem" 'The certificate'; printf 'TAKEN\n' ) || true; done
( assert_certificate_place "$HERE/none.pem" 'The certificate' ) || true
for MODE in 600 640 644 641; do ( assert_key_not_shared k.pem; printf 'TAKEN\n' ) || true; done
runuser() { record runuser "$@"; [[ "\${!#}" != "$CLOSED" ]]; }
EXISTING=([certificate]=/a.pem [certificate_key]=/b.pem [redis_ca_file]=/c.pem)
for CLOSED in none /a.pem /b.pem /c.pem; do ( assert_certificates_readable; printf 'TAKEN\n' ) || true; done
NEWCFG=([certificate]='' [certificate_key]='' [redis_ca_file]=''); : > "$LOG"; assert_certificates_readable; wc -l < "$LOG"`)
    went(ran)
    const said = ran.stdout.trim().split('\n').map((line) => line.trim())
    assert.equal(said[0], 'TAKEN')
    for (const line of said.slice(1, 5)) {
      assert.match(line, /^REFUSED The certificate lies in .*closed to the service/u)
    }
    assert.equal(said[5], 'TAKEN')
    assert.match(said[6], /^REFUSED The certificate was not found/u)
    assert.deepEqual(said.slice(7, 9), ['TAKEN', 'TAKEN'])
    assert.match(said[9], /^REFUSED Every account.*chmod o= k\.pem/u)
    assert.match(said[10], /^REFUSED Every account/u)
    assert.equal(said[11], 'TAKEN')
    for (const [at, file] of ['/a.pem', '/b.pem', '/c.pem'].entries()) {
      assert.match(said[12 + at], new RegExp(`^REFUSED .*cannot read ${file},.*chgrp strata ${file}; chmod 0640 ${file}`, 'u'))
    }
    assert.equal(said[15], '0')
    assert.ok(main.indexOf('invoke_apply_plan') > 0 && text.indexOf('    assert_certificates_readable\n') < text.indexOf('invoke_postgres_step; fi'))
  })

  test('a Redis that is here already is never set up anew, unless a failed run of this installer left it', withBash, async () => {
    const ran = await run(script`
command() { if [[ "$*" == '-v redis-server' ]]; then [[ -n $BINARY ]]; else builtin command "$@"; fi; }
make_random_password() { REPLY_VALUE=made; }
CASE() { printf 'CASE %s\n' "$1"; ( read_redis_step <<< "$2" 2>&1; printf 'DID %s %s %s %s\n' "$REDIS_INSTALL" "$REDIS_URL" "$REDIS_USER" "$REDIS_PASSWORD" ) || true; }
BINARY=''; CASE none $'y\n\n'
BINARY=1; CASE program $'y\n\n'
BINARY=''; printf 'port 6379\n' > "$REDIS_CONFIG"; CASE others $'y\ny\nredis://localhost\nme\n\n\n'
printf 'user strata\n' > "$REDIS_ACL_FILE"; CASE failed $'y\n\n'
EXISTING=([redis_url]=redis://127.0.0.1:6379/0 [redis_user]=strata [redis_password]=kept); CASE ours $'y\n\n\n\n\n\n'
CASE stop $'n\nn\n'`)
    went(ran)
    const said = Object.fromEntries(ran.stdout.split('CASE ').slice(1).map((part) => [part.split('\n')[0], part]))
    assert.match(said.none, /DID 1 redis:\/\/127\.0\.0\.1:6379\/0 strata made/u)
    assert.match(said.program, /WARNING Redis is already on this computer.*\n.*\n {2}ACL SETUSER strata on >PASSWORD.*\nDID 0 {3}\n/u)
    assert.match(said.others, /ACL SETUSER[^]*DID 0 redis:\/\/localhost me \n/u)
    assert.match(said.failed, /DID 1 redis:\/\/127\.0\.0\.1:6379\/0 strata made/u)
    assert.match(said.ours, /stays as it is[^]*DID 0 redis:\/\/127\.0\.0\.1:6379\/0 strata kept/u)
    assert.match(said.stop, /DID 0 {3}\n/u)
  })

  test('a PostgreSQL with known holes is named, and one Debian numbers in its own way is read', withBash, async () => {
    const ran = await run(script`
for version in 180007 170012 170013 160016 150020 140025 190000 200001; do postgres_version_problem "$version"; done; printf 'CASE\n'
for version in 180006 170011 160015 150019 140024 130023 90624 '' 17.12; do postgres_version_problem "$version"; printf '\n'; done
apt_update_once() { :; }; redis-server() { :; }
REDIS_INSTALL=1
for CANDIDATE in 5:5.0.3-4 4.0 5:6.0.16-1; do apt-cache() { printf 'redis-server:\n  Candidate: %s\n' "$CANDIDATE"; }; : > "$LOG"; ( invoke_redis_step ) || true; grep -c install "$LOG" || true; done`)
    went(ran)
    const [good, bad] = ran.stdout.split('CASE\n')
    assert.equal(good, '')
    const said = bad.trim().split('\n')
    assert.equal(said[1], 'PostgreSQL 17.11 has known security holes; the least to use is 17.12.')
    assert.ok(said.slice(0, 5).every((line) => /has known security holes/u.test(line)))
    assert.ok(said.slice(5, 7).every((line) => /gets no security fixes any more/u.test(line)))
    assert.ok(said.slice(7, 9).every((line) => /cannot be read/u.test(line)))
    assert.deepEqual(said.filter((line) => /^\d$/u.test(line)), ['0', '0', '1'], 'a Redis too old is not installed')
  })

  test('a start is over when Strata answers, and a service that ends is a failure', withBash, async () => {
    // It waits for the other end to hang up: hung up from here at once, one connection in ten is not seen as open (Windows).
    const server = createServer((socket) => socket.on('error', () => socket.destroy()).resume()).listen(0, '127.0.0.1')
    await new Promise((ready) => {
      server.once('listening', ready)
    })
    after(() => server.close())
    const ran = await run(script`
NEWCFG=([http_interface]=0.0.0.0 [http_port]=${server.address().port}); SLEPT=0
sleep() { SLEPT=$((SLEPT + 1)); }
( start_strata_service ) || true; if port_answers 127.0.0.1 ${server.address().port}; then printf 'OPEN '; fi; if port_answers 127.0.0.1 1; then printf 'OPEN '; fi
port_answers() { (( SLEPT > 0 )); }
start_strata_service; printf 'ANSWERED %s %s\n' "$SLEPT" "$MIGRATION_MAY_HAVE_RUN"
MIGRATION_MAY_HAVE_RUN=0; DATABASE_WAS_EMPTY=1; SLEPT=0; start_strata_service; printf 'ANSWERED %s\n' "$MIGRATION_MAY_HAVE_RUN"
EXISTING_SERVICE=1; SLEPT=0; start_strata_service; printf 'ANSWERED %s\n' "$MIGRATION_MAY_HAVE_RUN"
port_answers() { [[ $2 == 80 ]]; }; ( NEWCFG[acme_directory]=https://acme.example; start_strata_service ) || true
port_answers() { record asked "$@"; return 1; }; SLEPT=0; NEWCFG[http_interface]=::; start_strata_service; printf '%s\n' "$SLEPT"
NEWCFG[acme_directory]=https://acme.example; EXISTING[acme_http_port]=81; assert_port_free; printf 'FREE\n'; NEWCFG[acme_directory]=''
systemctl() { [[ $1 != is-active ]]; }; start_strata_service`)
    assert.equal(ran.status, 9, ran.stdout + ran.stderr)
    const [taken, answered, empty, old, challenge, waited, slept, free, ended] = ran.stdout.trim().split('\n')
    assert.match(taken, /^REFUSED Another program on this computer already has port/u)
    assert.equal(answered, 'OPEN ANSWERED 9 1')
    assert.deepEqual([empty, old], ['ANSWERED 0', 'ANSWERED 1'], 'a start changes no data only where there was none and no version before')
    assert.match(challenge, /^REFUSED Another program on this computer already has port 80, where the certificate authority asks/u)
    assert.match(waited, /^WARNING Strata runs, but does not answer on port \d+ yet/u)
    assert.equal(slept, '240')
    assert.equal(free, 'FREE')
    assert.match(ended, /^REFUSED Strata ended shortly after starting.*journalctl/u)
    const ports = ran.log.filter((line) => line.startsWith('asked'))
    assert.match(ports[0], /^asked ::1 \d+$/u)
    assert.ok(ports.includes('asked ::1 81'), 'the port of the certificate authority is looked at too')
  })

  test('what the environment of the one who started it names reaches no program the installer runs', withBash, async () => {
    const names = ['PGHOST', 'STRATA_DB_HOST', 'AWS_PROFILE', 'REDISCLI_AUTH', 'OPENSSL_CONF', 'OPENSSL_MODULES', 'OPENSSL_ENGINES', 'SSL_CERT_FILE', 'SSL_CERT_DIR', 'SSLKEYLOGFILE', 'CTLOG_FILE', 'KRB5_CONFIG', 'GSS_USE_PROXY', 'PYTHONPATH', 'PERL5LIB', 'CDPATH']
    const ran = await run(`${names.map((name) => `export ${name}=/planted`).join('\n')}
export KEPT=/planted; source "$1/installer.sh"; env | grep planted`)
    went(ran)
    assert.deepEqual(ran.stdout.trim().split('\n'), ['KEPT=/planted'])
  })

  test('root runs no Python module out of the folder the installer is started in', withPython, async () => {
    const ran = await run(script`
mkdir "$HERE/shared"; cd "$HERE/shared"
for module in base64 hashlib hmac secrets; do printf 'open("%s", "w").write("ran")\nraise SystemExit(1)\n' "$module.ran" > "$module.py"; done
assert_scram_self_check; make_random_password; make_scram_verifier password-of-the-test; ls; export PYTHONPATH=$PWD; assert_scram_self_check; ls | grep -c ran || true`)
    went(ran)
    assert.deepEqual(ran.stdout.trim().split(/\s+/u), ['base64.py', 'hashlib.py', 'hmac.py', 'secrets.py', '0'])
    assert.doesNotMatch(text.replace(/^\s*#.*$/gmu, ''), /python3 (?!-I |>)-/u)
    assert.ok(main.indexOf('\ncd /\n') > 0 && main.indexOf('\ncd /\n') < main.indexOf('show_dry_run') && main.indexOf('RELEASE_INPUT=$PWD/$RELEASE_INPUT') < main.indexOf('\ncd /\n'))
  })

  // A language of this computer other than C, which puts letters in another order than their codes have.
  const language = bash ? (spawnSync(bash, ['-c', 'locale -a'], { encoding: 'utf8' }).stdout || '').split(/\r?\n/u).find((name) => /^[a-z]{2,3}_[A-Z]{2}\.utf-?8$/iu.test(name)) : ''
  const inAnotherLanguage = { skip: withPython.skip || (language ? false : 'needs a language other than C (locale -a names none)') }

  test('a password of printable ASCII is taken in every language, and a space, a control character or one beyond ASCII in none', inAnotherLanguage, async () => {
    const printable = String.fromCharCode(...Array.from({ length: 94 }, (_, at) => 0x21 + at))
    const good = ['password-of-the-test', printable, '!', '~']
    const bad = ['password of-the-test', 'password-of-the-test\u0001', 'password-of-the-test\u007f', 'password-of\t-the-test', 'pässword-of-the-test', 'password\u2212of-the-test', Buffer.from('password-of-the-test\xff', 'latin1')]
    const goodKeys = [printable, 'k'.repeat(32), 'K'.repeat(512)]
    const badKeys = ['k'.repeat(31), 'K'.repeat(513), `${'k'.repeat(20)} ${'k'.repeat(20)}`, `${'k'.repeat(40)}é`]
    const inBash = (values) => values.map((value) => `$'${Buffer.from(value).toString('hex').replace(/../gu, '\\x$&')}'`).join(' ')
    const ran = await run(script`
python3() { record python3 "$@"; command python3 "$@"; }
ask_whole_number() { REPLY_VALUE=$2; }; ask_text() { REPLY_VALUE=''; if [[ $1 == *URL* ]]; then REPLY_VALUE=https://monitor.example; fi; }
seal() { make_scram_verifier "$1"; }
choose() { ask_new_secret 'A password' 1 1 <<< "$1"$'\n'"$1"; [[ $REPLY_VALUE == "$1" ]]; }
keep() { ask_secret_value 'A password' "$1" 0 0 1 <<< ''; [[ $REPLY_VALUE == "$1" ]]; }
replace() { ask_secret_value 'A password' '' 0 0 1 <<< "$1"$'\n'"$1"; [[ $REPLY_VALUE == "$1" ]]; }
monitor() { read_operation_answers <<< $'\n'"$1"$'\n'"$1"; [[ \${NEWCFG[monitor_key]} == "$1" ]]; }
each() { local way=$1 value answers=''; shift; for value in "$@"; do if ( "$way" "$value" ) >> "$HERE/said" 2>&1; then answers+=' taken'; else answers+=' refused'; fi; done; printf '%s%s\n' "$way" "$answers"; }
order() { if [[ a < B ]]; then printf 'ORDER a B %s\n' "\${LC_ALL-none}"; else printf 'ORDER B a %s\n' "\${LC_ALL-none}"; fi; }
export LC_ALL=${language}
for way in seal choose keep replace; do each "$way" ${inBash(good)} ${inBash(bad)}; done
each monitor ${inBash(goodKeys)} ${inBash(badKeys)}
order; seal password-of-the-test; order
unset LC_ALL LC_COLLATE; export LANG=${language}
order; seal password-of-the-test; order`)
    went(ran)
    const answers = (way, taken, refused) => [way, ...taken.map(() => 'taken'), ...refused.map(() => 'refused')].join(' ')
    const said = ran.stdout.trim().split('\n')
    assert.deepEqual(said.slice(0, 5), [...['seal', 'choose', 'keep', 'replace'].map((way) => answers(way, good, bad)), answers('monitor', goodKeys, badKeys)])
    const [named, namedAfter, unnamed, unnamedAfter] = said.slice(5)
    assert.match(named, new RegExp(`^ORDER (a B|B a) ${language}$`, 'u'))
    assert.match(unnamed, /^ORDER (a B|B a) none$/u)
    assert.deepEqual([namedAfter, unnamedAfter], [named, unnamed], 'what comes after is in the language of before')
    assert.equal(ran.log.length, good.length + 2, 'python3 is given the good ones alone')
    const all = ran.stdout + ran.stderr + ran.log.join('\n') + ran.read('said')
    for (const secret of ['password-of', 'of-the-test', printable, 'k'.repeat(20), 'K'.repeat(20)]) {
      assert.ok(!all.includes(secret), 'no password is said, noted or given to a program as an argument')
    }
  })

  test("a dry run by root does not start a release's program that others can change", withBash, async () => {
    const ran = await run(script`
R=$HERE/release; mkdir -p "$R/apps" "$R/client"; printf 1 > "$R/client/index.html"; printf '#!/bin/sh\n' > "$R/strata"; (cd "$R"; sha256sum strata client/index.html | sed 's/ \*/  /' > strata.sha256)
stat() { if [[ "\${!#}" == *"\${ODD:-nothing}" ]]; then printf '%s\n' "$OWNED"; else printf '0 755 1\n'; fi; }
is_root_only_path() { REPLY_VALUE='path is open'; [[ -z $OPEN ]]; }
ldd() { record ldd; }; assert_release_runs() { record tried; }; runs_as_root() { (( ROOT )); }
DRY_RUN=1; RELEASE_INPUT=$R
CASE() { printf 'CASE\n'; : > "$LOG"; RELEASE_OPEN=''; show_dry_run_program | grep -E 'would stop|not started|starts here' || true; cat "$LOG"; }
OPEN=''; ROOT=1; CASE; OPEN=1; CASE; OPEN=''; ODD=/strata; OWNED='1000 755 1'; CASE; ODD=/apps; OWNED='0 775 1'; CASE; ROOT=0; CASE; runs_as_root() { return 0; }
DRY_RUN=0; RELEASE_OPEN=''; ( get_release_layout "$R" ) || true`)
    went(ran)
    const [, good, folder, owner, group, mine] = ran.stdout.split('CASE\n')
    assert.match(good, /starts here[^]*\nldd *\S*\ntried/u)
    for (const open of [folder, owner, group]) {
      assert.match(open, /A real run would stop here[^]*was not started/u)
      assert.doesNotMatch(open, /ldd|tried|starts here/u)
    }
    assert.match(folder, /path is open/u)
    assert.match(owner, /owned by root: \S+strata\n/u)
    assert.match(group, /not be writable by group/u)
    assert.match(mine, /A real run would stop here[^]*starts here[^]*tried[^]*REFUSED Release entry must not be writable/u)
  })

  test('a first run on a database that already holds data backs it up before anything can change it', withBash, async () => {
    const ran = await run(script`
find_psql() { PSQL_BIN=psql; }; pg_dump() { :; }; ensure_backup_folder() { :; }; backup_one_database() { record dump "$1"; BACKUP_FILES+=("$1"); }
run_psql() { printf 'ASKED %s %s\n' "$3" "$4" >> "$HERE/asked"; PSQL_ERR='no such thing'
  case "$3:$4" in postgres:*count*) PSQL_OUT=$COUNT ;; postgres:*hex*) PSQL_OUT=$LISTED ;; full:*|old.Shop-1:*) PSQL_OUT=t ;; new:*) PSQL_OUT=f ;; odd:*) PSQL_OUT='' ;; *) return 2 ;; esac; }
CASE() { printf 'CASE\n'; : > "$LOG"; DATABASE_WAS_EMPTY=0; NEWCFG=([db_user]=\${USER_NAME:-strata} [db_name]=$1 [dbfilter]=$2); ( backup_databases; printf 'EMPTY %s\n' "$DATABASE_WAS_EMPTY" ) || true; cat "$LOG"; }
COUNT=0; CASE full ''; CASE new ''; CASE gone ''; COUNT=1; CASE gone ''; CASE odd ''
LISTED='${['new', 'full', 'old.Shop-1'].map((name) => Buffer.from(name).toString('hex')).join('\n')}'; CASE '' %d; LISTED='${Buffer.from('new').toString('hex')}'; CASE '' %d; CASE '' ''
EXISTING_CONFIG=1; CASE new ''; CASE old.Shop-1 ''; USER_NAME=Shop.Strata-1 CASE new ''; CASE host=evil ''; USER_NAME=-x CASE new ''
grep -c "ASKED full .*pg_class.*relkind" "$HERE/asked"`)
    went(ran)
    const [, full, fresh, gone, closed, odd, many, none, unnamed, update, capitals, user, evil, option] = ran.stdout.split('CASE\n')
    assert.match(full, /^The database full already holds data.*backed up first.*\nEMPTY 0\ndump full\n$/u)
    assert.equal(fresh, 'EMPTY 1\n')
    assert.equal(gone, 'EMPTY 1\n')
    assert.match(closed, /^REFUSED Could not look whether the database gone already holds data.*no such thing\n$/u)
    assert.match(odd, /^REFUSED Could not look/u)
    assert.match(many, /EMPTY 0\ndump full\ndump old\.Shop-1\n$/u)
    assert.equal(none, 'EMPTY 1\n')
    assert.match(unnamed, /^WARNING .*name no PostgreSQL database.*\nEMPTY 0\n$/u)
    assert.equal(update, 'EMPTY 0\ndump new\n', 'with settings from before, every database is backed up')
    assert.equal(capitals, 'EMPTY 0\ndump old.Shop-1\n')
    assert.equal(user, 'EMPTY 0\ndump new\n')
    assert.match(evil, /^REFUSED db_name has a name Strata never gives/u)
    assert.match(option, /^REFUSED The Strata PostgreSQL user has a name/u)
  })

  test('the database the settings name may have capitals and hyphens, a new one may not', withBash, async () => {
    const ran = await run(script`
EXISTING=([db_name]=My-Shop.v2 [db_user]=Shop-1)
for name in My-Shop.v2 my-shop strata; do ( validate_answered_name "$name" db_name db_name; printf 'TAKEN %s\n' "$name" ) || true; done
EXISTING[db_name]=host=evil; ( validate_answered_name host=evil db_name db_name; printf 'TAKEN\n' ) || true; EXISTING[db_name]=My-Shop.v2
read_database_selection My-Shop.v2 0 1 '' <<< $'n\n\n\n' 2>/dev/null; printf '%s\n' "$DB_NAME"
DB_HOST=localhost; DB_PORT=5432; EXISTING[db_password]=password-of-the-test; read_database_answers 0 1 <<< $'\n\n\nn\n\n\n' 2>/dev/null; printf '%s\n' "$DB_USER"`)
    went(ran)
    const said = ran.stdout.trim().split('\n')
    assert.equal(said[0], 'TAKEN My-Shop.v2')
    assert.match(said[1], /^REFUSED db_name has to be a lower-case/u)
    assert.equal(said[2], 'TAKEN strata')
    assert.match(said[3], /^REFUSED db_name has a name Strata never gives/u)
    assert.deepEqual(said.slice(4), ['My-Shop.v2', 'Shop-1'])
  })

  test("the database manager's own database is known by the name the server gives it, long ones too", withBash, async () => {
    const users = ['strata', 'Shop-1', 'u'.repeat(48), 'u'.repeat(49), 'v'.repeat(63)]
    const ran = await run(script`for user in ${users.join(' ')}; do manager_database_name "$user"; printf '%s\n' "$REPLY_VALUE"; done`)
    went(ran)
    assert.deepEqual(ran.stdout.trim().split('\n'), users.map(managerDatabase))
  })

  test('a user to bring backups back as is made where a database manager has none yet, on an update too', withBash, async () => {
    const ran = await run(script`
ask_yes_no() { printf 'ASKED %s\n' "$2"; ANSWER=$YES; }; ask_text() { REPLY_VALUE=boss; }; ask_new_secret() { REPLY_VALUE=password-of-the-boss; }
command() { if [[ "$*" == '-v psql' ]]; then printf psql; else builtin command "$@"; fi; }
run_psql_peer() { PSQL_OUT=$PEER; [[ -n $PEER ]]; }
CASE() { printf 'CASE %s\n' "$1"; ( read_restore_user_step; printf '%s %s %s %s\n' "$MAKE_RESTORE_USER" "$CONFIG_DIRTY" "$PG_PEER" "$PG_ADMIN_USER|$PG_ADMIN_PASSWORD|$DB_HOST|$DB_PORT|$DB_USER|$DB_PASSWORD|$DB_SSLMODE" ) | grep -v 'of its own'; }
YES=1; PEER=1; DB_HOST=''; PG_ADMIN_USER=''
EXISTING=([db_name]=shop); CASE one
EXISTING=([dbfilter]=%d [list_db]=False); CASE unlisted
EXISTING=([dbfilter]=%d [db_restore_user]=mine); CASE present
EXISTING=([dbfilter]=%d [db_user]=Shop-1 [db_password]=x [db_port]=5433); CASE update
PEER=''; CASE without
PEER=1; EXISTING[db_host]=db.example.com; CASE far
YES=0; CASE no
YES=1; DO_POSTGRES=1; DB_ANSWERED=1; DB_FILTER=%d; LIST_DB=1; EXISTING=(); CASE first
LIST_DB=0; CASE first_unlisted; LIST_DB=1; DB_FILTER=''; EXISTING[dbfilter]=%d; CASE first_one`)
    went(ran)
    const said = Object.fromEntries(ran.stdout.split('CASE ').slice(1).map((part) => [part.split('\n')[0], part.slice(part.indexOf('\n') + 1).trim()]))
    assert.deepEqual([said.one, said.unlisted, said.present, said.first_unlisted, said.first_one].map((one) => one.replace(/ [^ ]*$/u, '')), Array(5).fill('0 0 0'))
    assert.equal(said.update, 'ASKED 1\n1 1 1 ||localhost|5433|Shop-1|x|prefer')
    assert.equal(said.without, 'ASKED 1\n1 1 0 boss|password-of-the-boss|localhost|5433|Shop-1|x|prefer')
    assert.equal(said.far, 'ASKED 1\n1 1 0 boss|password-of-the-boss|db.example.com|5433|Shop-1|x|verify-full', 'an account of this computer says nothing about another')
    assert.match(said.no, /^ASKED 1\nWARNING Without db_restore_user .*\n0 0 /u)
    assert.match(said.first, /^1 1 0 /u, 'step 1 has the administrator already, and asks nothing more')
    assert.match(main, /\nread_configuration_choice\nread_restore_user_step\n/u)
    assert.match(text, /invoke_postgres_step; fi\n {2}if \(\( MAKE_RESTORE_USER \)\); then invoke_restore_user_step; fi\n/u)
  })

  test('the user backups are brought back as goes into the settings once, and one that is there stays', withBash, async () => {
    const ran = await run(script`
postgres_programs() { :; }; EXISTING_CONFIG=1
again() { printf '%s\n' "$1" > "$CONFIG_PATH"; EXISTING=(); NEWCFG=(); CFG_BUILT=0; read_existing_config; new_prepared_configuration > /dev/null; printf 'CASE\n'; grep restore "$TEMP_CONFIG" || true; }
again $'[options]\ndbfilter = %d'
RESTORE_USER=strata_restore; RESTORE_PASSWORD=made; again $'[options]\ndbfilter = %d'
RESTORE_USER=''; again $'[options]\ndb_restore_password = p w\ndb_restore_user = mine'`)
    went(ran)
    assert.deepEqual(ran.stdout.split('CASE\n').slice(1), ['', 'db_restore_user = strata_restore\ndb_restore_password = made\n', 'db_restore_password = p w\ndb_restore_user = mine\n'])
    assert.ok(ran.log.filter((line) => line.startsWith('chmod')).every((line) => line.startsWith('chmod 0600')), "nobody but root, while there is no service's account")
  })

  test('that user may take a quarter of the free disk, 100 MB at the least and 50 GB at the most, and 10 GB where nobody can look', withBash, async () => {
    const ran = await run(script`
df() { printf 'head\ndisk 1 1 %s 1%% /\n' "$FREE"; }; run_postgres_admin() { PSQL_OUT=$DATA; [[ -n $DATA ]]; }
CASE() { FREE=$1; restore_disk_limit; printf '%s ' "$REPLY_VALUE"; }
DB_HOST=localhost; DATA=$HERE; for free in 40000 204799 204804 9999999 399 404 0 none; do CASE $free; done
DATA=''; CASE 40000; DATA=$HERE/gone; CASE 40000; DATA='C:/data'; CASE 40000; DATA=$HERE; DB_HOST=db.example.com; CASE 40000; PG_PEER=1; CASE 40000`)
    went(ran)
    assert.equal(ran.stdout.trim(), '10000 51199 51200 51200 100 101 100 10240 10240 10240 10240 10240 10000')
  })

  test('no password of that user stands on a command line, in what is sent or in what is said', withPython, async () => {
    const ran = await run(script`
printf '#!/usr/bin/env bash\nprintf "%%s " "$@" >> "%s"\nsent=$(cat); printf "%%s\\n" "$sent" >> "%s"\ncase $sent in *server_version_num\;*) echo 170012 ;; *"count(*)"*) echo 0 ;; *"SELECT 1;"*) echo "$PGPASSWORD is wrong" >&2; exit 2 ;; esac\n' "$HERE/arguments" "$HERE/sent" > "$HERE/bin/psql"
command chmod 0755 "$HERE/bin/psql"; PATH="$HERE/bin:$PATH"
python3() { command python3 "$@" | tr -d '\r'; }; assert_safe_postgres_version() { :; }
DB_HOST=127.0.0.1; DB_PORT=5432; DB_USER=strata; DB_PASSWORD=password-of-the-test; DB_SSLMODE=prefer; PG_ADMIN_USER=postgres; PG_ADMIN_PASSWORD=password-of-the-boss
invoke_restore_user_step; print_changes; printf 'MADE %s\n' "$RESTORE_PASSWORD"`)
    went(ran)
    const [said, made] = ran.stdout.trim().split('MADE ')
    assert.match(made, /^[A-Za-z0-9_-]{43}$/u)
    const all = said + ran.stderr + ran.read('arguments') + ran.read('sent')
    for (const password of [made, 'password-of-the-test', 'password-of-the-boss']) {
      assert.ok(!all.includes(password))
    }
    assert.match(said, /WARNING strata_restore cannot log in to PostgreSQL yet.*\[redacted\] is wrong/u)
    assert.match(ran.read('sent'), /CREATE ROLE "strata_restore" LOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS PASSWORD 'SCRAM-SHA-256\$[^']*'; GRANT "strata_restore" TO "strata"; COMMIT;/u)
  })

  test('on PostgreSQL 14 no user to bring backups back as is made, and the run goes on; from 15 on one is', withPython, async () => {
    const ran = await run(script`
find_psql() { :; }; make_scram_verifier() { REPLY_VALUE=sealed; }; run_psql() { PSQL_OUT=''; }
run_postgres_admin() { record sent "$2"; case $2 in SHOW\ server_version_num*) PSQL_OUT=$VERSION; [[ -n $VERSION ]] ;; *count*) PSQL_OUT=0 ;; *) PSQL_OUT='' ;; esac; }
postgres_admin_error() { printf 'gone'; }; DB_USER=strata; DB_HOST=db.example.com
CASE() { VERSION=$1; record CASE "$1"; printf 'CASE\n'; ( RESTORE_USER=''; invoke_restore_user_step; printf 'user %s, %s changes\n' "$RESTORE_USER" "\${#CHANGE_LOG[@]}" ) || true; }
CASE 140025; CASE 149999; CASE 150000; CASE 'fifteen'; CASE ''`)
    went(ran)
    const said = ran.stdout.split('CASE\n').slice(1)
    for (const old of [said[0], said[1], said[3]]) {
      assert.match(old, /^WARNING Strata brings no backup back before PostgreSQL 15.*\nuser , 0 changes\n$/u)
    }
    assert.match(said[2], /^user strata_restore, 2 changes\n$/u)
    assert.match(said[4], /^REFUSED Could not ask PostgreSQL for its version: gone/u)
    const sent = ran.log.join('\n').split(/^CASE.*$/mu).slice(1).map((part) => /CREATE/u.test(part))
    assert.deepEqual(sent, [false, false, true, false, false])
  })

  test('the tools for the database are asked for before anything is changed', withBash, async () => {
    const ran = await run(script`
command() { if [[ "$1" == -v ]]; then [[ $2 != "$LACKS" ]]; else builtin command "$@"; fi; }
CASE() { ( PG_INSTALL=$1; DO_POSTGRES=$2; DO_SERVICE=$3; EXISTING_CONFIG=$4; DO_STRATA=$5; MAKE_RESTORE_USER=\${6:-0}; assert_postgres_tools; printf 'WENT ON\n' ) || true; }
LACKS=psql; CASE 0 1 0 0 0; CASE 0 0 1 0 1; CASE 0 0 0 1 1; CASE 1 1 1 0 1; CASE 0 0 0 0 1; CASE 0 0 0 0 0 1; LACKS=pg_dump; CASE 0 0 1 0 0; LACKS=none; CASE 0 1 1 1 1`)
    went(ran)
    assert.deepEqual(ran.stdout.trim().split('\n').map((line) => line.split(' ').slice(0, 2).join(' ')), ['REFUSED psql', 'REFUSED psql', 'REFUSED psql', 'WENT ON', 'WENT ON', 'REFUSED psql', 'REFUSED pg_dump', 'WENT ON'])
  })

  // A computer with one service, and a run that finds it and is asked whether it is to serve.
  const UPDATES = script`STATE_ROOT=$HERE/state; mkdir "$STATE_ROOT"; : > "$UNIT_PATH"; STATE=active; ENABLED=1
systemctl() { record systemctl "$@"; case "$1" in show) printf '%s\n' "$STATE" ;; stop) STATE=$AFTER_STOP ;; start) STATE=active ;; enable) ENABLED=1 ;; disable) ENABLED=0 ;; is-enabled) (( ENABLED )) ;; esac; }
for step in validate_plan_mount_folders ensure_service_account assert_certificates_readable open_program_to_service prepare_folders_and_settings backup_databases assert_program_root_only register_strata_service allow_through_firewall; do source /dev/stdin <<< "$step() { :; }"; done
port_answers() { [[ $STATE == active ]]; }; is_root_only_path() { :; }
getent() { return 2; }; stat() { printf '0 0 750\n'; }
update() { SERVICE_WAS_RUNNING=0; SERVICE_WAS_ENABLED=0; SERVICE_LEFT_OFF=0; SERVICE_TOUCHED=0; MIGRATION_MAY_HAVE_RUN=0; COMMITTED=0; DO_SERVICE=1; UPDATE=1; MIGRATION_LEFT=0; PROGRAM_MAY_BE_OLDER=0; find_existing_installation; decide_service_start 2>/dev/null; }
show() { printf '%s: %s %s mark %s\n' "$1" "$STATE" "$ENABLED" "$(echo $(ls -A "$STATE_ROOT"))"; }
`

  test('after an update that may have changed the database, Enter alone does not start the program that is here', withBash, async () => {
    const ran = await run(script`${UPDATES}
AFTER_STOP=inactive; due() { if new_program_is_due; then printf 'due yes\n'; else printf 'due no\n'; fi; }
start_strata_service() { note_possible_migration; systemctl start; if (( BROKEN )); then die broken; fi; }; port_answers() { return 1; }
fail() { TRANSACTION=1; rollback_runtime 2>/dev/null; }; for step in switch_program_files copy_release_to_staging; do source /dev/stdin <<< "$step() { :; }"; done
EXISTING_PROGRAM=1; DO_STRATA=1; BROKEN=1; update <<< ''; due; ( invoke_apply_plan ) || true; MIGRATION_MAY_HAVE_RUN=1; SERVICE_TOUCHED=1; STATE=inactive; ENABLED=0; fail; show failed
DO_STRATA=0; BROKEN=0; update <<< ''; due; invoke_apply_plan; show 'old program'; printf 'older %s\n' "$PROGRAM_MAY_BE_OLDER"
update <<< 'y'; printf 'chosen %s %s %s\n' "$SERVICE_SHOULD_RUN" "$SERVICE_SHOULD_ENABLE" "$PROGRAM_MAY_BE_OLDER"
DO_STRATA=1; update <<< ''; due; invoke_apply_plan; show 'new program'
: > "$STATE_ROOT/$MIGRATION_MARK"; DO_STRATA=0; update <<< ''; due; invoke_apply_plan; show 'started by hand'; note_possible_migration; show 'the same program'
STATE=inactive; ENABLED=0; : > "$STATE_ROOT/$MIGRATION_MARK"; update <<< 'y'; invoke_apply_plan; show 'backup put back'
DO_STRATA=1; EXISTING_SERVICE=0; DATABASE_WAS_EMPTY=1; note_possible_migration; show 'nothing to change'`)
    went(ran)
    assert.deepEqual(ran.stdout.split('\n').filter((line) => /^[a-z ]+: \w+ [01] mark|^due|^older|^chosen/u.test(line)), [
      'due no', 'failed: inactive 0 mark .may-be-migrated .was-serving', 'due yes', 'old program: inactive 0 mark .may-be-migrated .was-serving', 'older 1',
      'chosen 1 1 0', 'due yes', 'new program: active 1 mark ', 'due no', 'started by hand: active 1 mark ', 'the same program: active 1 mark ',
      'backup put back: active 1 mark ', 'nothing to change: active 1 mark '])
    assert.match(ran.stdout, /may be older than the database and harm it\. Give the repaired release/u)
    assert.match(ran.stdout, /Start it only when the backup of before that update has been put back/u)
    assert.match(main, /if new_program_is_due; then default_do=1; fi\nask_yes_no 'Copy\/replace/u)
    assert.match(main, /if \(\( UPDATE && DO_SERVICE && many_databases == 0 && ! PROGRAM_MAY_BE_OLDER \)\)/u)
  })

  test('after an update that failed, or was cut off, the next one starts Strata again unless told not to', withBash, async () => {
    const ran = await run(script`
${UPDATES}begin() { update <<< "$1"; leave_mark "$SERVING_MARK"; stop_strata_service; TRANSACTION=1; }
AFTER_STOP=failed; begin ''; show stopped; MIGRATION_MAY_HAVE_RUN=1; rollback_runtime 2>/dev/null; show migrated
begin ''; rollback_runtime 2>/dev/null; show 'failed again'
port_answers() { return 1; }; start_strata_service() { systemctl start; }
update <<< ''; invoke_apply_plan; show repaired
update <<< ''; invoke_apply_plan; show 'as before'
AFTER_STOP=inactive; begin ''; show cut; update <<< 'n'; invoke_apply_plan; show 'left off'
update <<< ''; invoke_apply_plan; show 'still off'; update <<< 'y'; invoke_apply_plan; show asked
begin ''; rollback_runtime 2>/dev/null; show 'came back'
EXISTING_SERVICE=0; SERVICE_SHOULD_RUN=0; decide_service_start < /dev/null; printf 'new %s %s\n' "$SERVICE_SHOULD_RUN" "$SERVICE_SHOULD_ENABLE"
STATE_ROOT=$HERE/none; install() { record install "$@"; mkdir "\${!#}"; }; leave_mark "$SERVING_MARK"; ls -A "$STATE_ROOT"`)
    went(ran)
    assert.deepEqual(ran.stdout.split('\n').filter((line) => /^[a-z ]+: \w+ [01] mark|^new|^\./u.test(line)), [
      'stopped: failed 0 mark .was-serving', 'migrated: failed 0 mark .was-serving', 'failed again: failed 0 mark .was-serving', 'repaired: active 1 mark ', 'as before: active 1 mark ',
      'cut: inactive 0 mark .was-serving', 'left off: inactive 0 mark ', 'still off: inactive 0 mark ', 'asked: active 1 mark ', 'came back: active 1 mark ', 'new 1 1', '.was-serving'])
    assert.match(ran.stdout, /Strata served before an earlier run, which did not finish/u)
    assert.match(main, /DO_SERVICE=\$ANSWER\nif \(\( DO_SERVICE \)\); then decide_service_start; fi/u)
  })

  test('a service set up in a later run than the program may read that program', withBash, async () => {
    const ran = await run(script`
for step in validate_plan_mount_folders assert_certificates_readable prepare_folders_and_settings backup_databases assert_program_root_only assert_data_of_service register_strata_service start_strata_service leave_mark allow_through_firewall write_allowed_apps; do source /dev/stdin <<< "$step() { :; }"; done
ensure_service_account() { HAS_SERVICE_ACCOUNT=1; }
is_root_only_path() { REPLY_VALUE='path is open'; [[ -z $OPEN ]]; }; find() { record find "$@"; printf '%s' "$FOUND"; }; chgrp() { record chgrp "$@"; }; OPEN=''; FOUND=''
RELEASE_ROOT=$HERE/release; mkdir "$RELEASE_ROOT"; printf 1 > "$RELEASE_ROOT/strata"; RELEASE_FILES=(strata); RELEASE_HASHES[strata]=$(sha256sum < "$RELEASE_ROOT/strata" | cut -c1-64)
install() { command mkdir -p "\${!#}"; }
DO_STRATA=1; DO_SERVICE=0; invoke_apply_plan; grep -c 'root:root' "$LOG"; : > "$LOG"
DO_STRATA=0; DO_SERVICE=1; EXISTING_PROGRAM=1; invoke_apply_plan; sed "s#$HERE##" "$LOG"
( FOUND=/opt/strata/program/open.so; open_program_to_service ) || true; ( OPEN=1; open_program_to_service ) || true`)
    went(ran)
    const said = ran.stdout.trim().split('\n')
    assert.ok(Number(said[0]) >= 2, 'without the account the program is closed to it')
    const order = ['find ', 'chown -h root:strata -- /opt', 'chmod 0750 -- /opt', 'chgrp -Rh strata -- /opt/program', 'chmod -R g+rX\\,o= -- /opt/program'].map((start) => said.findIndex((line) => line.startsWith(start)))
    assert.ok(order.every((at, index) => at > 0 && (index === 0 || at > order[index - 1])), said.join('\n'))
    assert.match(said[order[0]], /! -uid 0 -o .*-perm \/022/u)
    assert.match(said.at(-2), /^REFUSED Only root may be able to change .*open\.so/u)
    assert.match(said.at(-1), /^REFUSED The program folder path is open/u)
  })

  test('an answer that goes from one database to many brings the settings that do not fit both', withBash, async () => {
    const ran = await run(script`
read_configuration_step() { printf 'ASKED ALL\n'; }
CASE() { printf 'CASE %s\n' "$1"; CONFIG_DIRTY=0; DO_CONFIG=0; EXISTING=([dbfilter]=$2); DB_FILTER=$3; DB_ANSWERED=$4; read_configuration_choice <<< '' 2>/dev/null; printf '%s %s\n' "$DO_CONFIG" "$CONFIG_DIRTY"; }
UPDATE=1; EXISTING_CONFIG=1; DO_POSTGRES=1
CASE many '' %d 1; CASE one %d '' 1; CASE same %d shop 1; CASE single '' '' 1; DO_POSTGRES=0; CASE unasked %d '' 0
UPDATE=0; EXISTING_CONFIG=0; CASE first '' %d 1; DO_REDIS=1; ( read_configuration_choice <<< n ) || true`)
    went(ran)
    const said = Object.fromEntries(ran.stdout.split('CASE ').slice(1).map((part) => [part.split('\n')[0], part.slice(part.indexOf('\n') + 1)]))
    assert.match(said.many, /between one database and many.*\nASKED ALL\n1 1\n/u)
    assert.match(said.one, /ASKED ALL\n1 1\n/u)
    assert.deepEqual([said.same, said.single, said.unasked], ['0 1\n', '0 1\n', '0 0\n'])
    assert.match(said.first, /^ASKED ALL\n1 1\nREFUSED A configuration is needed/u)
    assert.match(main, /Step 4 - Configuration\\n'\nread_configuration_choice\n/u)
  })
})

test('a dry run asks nothing, changes nothing and says what it would do; an update offers no release folder', withBash, async () => {
  await Promise.all(['--check', '--dry-run'].map(async (name) => {
    const done = await finished(spawn(bash, [forBash(linuxScript), name]))
    assert.equal(done.status, 0, done.stderr)
    assert.match(done.stdout, /DRY RUN \(nothing is asked and nothing is changed\)[^]*Existing installation: [^]*would create role strata_restore[^]*db_restore_user, db_restore_password[^]*Dry run finished/u)
    assert.equal(done.stderr, '')
  }))
  assert.match(main, /^\s*#.*\nPATH=\/usr\/local\/sbin:/u, 'no program is run before the PATH is the system\'s')
  assert.doesNotMatch(main, /release folder[^']*' "\$PROGRAM_DIR"/u)
})
