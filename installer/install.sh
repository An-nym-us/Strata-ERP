#!/usr/bin/env bash
# Installs or updates Strata on Debian/Ubuntu (apt and systemd), asking before each step.
# Run as root: sudo bash installer/install.sh [--check] [--release-dir DIR] [--allow-firewall-from WHO]

set -Eeuo pipefail
umask 077

PROGRAM_PARENT=/opt/strata
PROGRAM_DIR=/opt/strata/program
STATE_ROOT=/var/lib/strata
# What an unfinished run leaves in the state folder for the next one (leave_mark), and what that one says of the second.
SERVING_MARK=.was-serving
MIGRATION_MARK=.may-be-migrated
OLDER_PROGRAM='An update before this one did not finish and may have changed the database, so the program that is here may be older than the database and harm it.'
SERVICE_HOME=/var/lib/strata/home
CONFIG_DIR=/etc/strata
CONFIG_PATH=/etc/strata/strata.conf
UNIT_PATH=/etc/systemd/system/strata.service
SERVICE_NAME=strata.service
SERVICE_USER=strata
SERVICE_GROUP=strata
BACKUP_DIR=/var/backups/strata
REDIS_CONFIG=/etc/redis/redis.conf
REDIS_WORK_DIR=/etc
POSTGRES_ROOT=/usr/lib/postgresql
REDIS_ACL_FILE=/etc/redis/strata-users.acl

DRY_RUN=0
RELEASE_INPUT=''
FIREWALL_SOURCES=()
TRANSACTION=0
COMMITTED=0
CHANGE_LOG=()

EXISTING_CONFIG=0
EXISTING_PROGRAM=0
EXISTING_SERVICE=0
EXISTING_ADMIN_HASH=''
RUN_KIND=first
declare -A EXISTING=()
declare -A NEWCFG=()
declare -A MANAGED_KEYS=()

CONFIG_KEYS=(
  db_host db_port db_user db_password db_sslmode
  db_name dbfilter list_db db_restore_user db_restore_password pg_path
  redis_url redis_user redis_password redis_ca_file
  http_interface http_port https
  certificate certificate_key
  acme_directory acme_names acme_email acme_agree_terms
  data_dir files_dir secrets_dir addons_path apps_allowed client_dir
  limit_time_real limit_memory_mb max_cron_threads
  sentry_dsn monitor_url monitor_key monitor_name
)
for _key in "${CONFIG_KEYS[@]}"; do MANAGED_KEYS[$_key]=1; done
unset _key

# Clear what this process and its children would take from the environment of whoever started it: every PG*, STRATA_* and AWS_*
# variable and Redis' password; what names a library or a module to load, as the settings of OpenSSL and Kerberos can; and
# CDPATH, with which "cd" goes to other folders than the ones named.
for _name in $(compgen -e); do
  case $_name in
    PG*|STRATA_*|AWS_*|REDISCLI_*|OPENSSL*|SSL*|CTLOG_FILE|KRB5*|GSS*|LD_*|PERL*|PYTHON*|CDPATH) unset "$_name" ;;
  esac
done
unset _name

DO_POSTGRES=0
PG_INSTALL=0
DB_HOST=''
DB_PORT=''
DB_USER=''
DB_PASSWORD=''
DB_SSLMODE=''
DB_NAME=''
DB_FILTER=''
LIST_DB=0
DB_ANSWERED=0
PG_ADMIN_USER=''
PG_ADMIN_PASSWORD=''
PG_PEER=0
MAKE_RESTORE_USER=0
RESTORE_USER=''
RESTORE_PASSWORD=''
APT_UPDATED=0
PSQL_BIN=''
PSQL_OUT=''
PSQL_ERR=''
PSQL_ERR_FILE=''

DO_REDIS=0
REDIS_INSTALL=0
REDIS_URL=''
REDIS_USER=''
REDIS_PASSWORD=''
REDIS_CA_FILE=''

DO_STRATA=0
RELEASE_ROOT=''
RELEASE_OPEN=''
RELEASE_CLIENT_REL=''
RELEASE_FILES=()
declare -A RELEASE_HASHES=()
OWN_APPS=()
PACKAGES=()
STAGED_PROGRAM=''

DO_CONFIG=0
CONFIG_DIRTY=0
CFG_BUILT=0
CHANGE_ADMIN=0
NEW_ADMIN_PASSWORD=''

DO_SERVICE=0
HAS_SERVICE_ACCOUNT=0
SERVICE_TOUCHED=0
SERVICE_REGISTERED_THIS_RUN=0
SERVICE_WAS_RUNNING=0
SERVICE_WAS_ENABLED=0
# Asks a database whether its administrator (base.user_admin) still has to choose a password; so has one Strata never opened.
ADMINISTRATOR_QUESTION="SELECT to_regclass('res_users') IS NULL AS nobody_yet \\gset
\\if :nobody_yet
SELECT true;
\\else
SELECT COALESCE((SELECT u.must_change_password FROM res_users u JOIN ir_model_data d ON d.res_id = u.id WHERE d.module = 'base' AND d.name = 'user_admin'), false);
\\endif"
# The question Strata's server asks before each restore about the user a backup is brought back as (WhyNotRestoreAs in
# src/storage/PostgresRestoring.cpp), word for word; the quoted name goes behind it. An empty answer: that user will do.
RESTORE_USER_QUESTION="SELECT CASE WHEN current_setting('server_version_num')::integer < 150000 THEN 'PostgreSQL 14 lets it take itself away from the user Strata works as, and keep a password the backup gave it: from version 15 on one can be brought back' WHEN rolname = current_user THEN 'it is the user Strata works as' WHEN NOT rolcanlogin THEN 'it may not log in' WHEN rolsuper OR rolcreatedb OR rolcreaterole OR rolreplication OR rolbypassrls OR EXISTS (SELECT 1 FROM pg_catalog.pg_auth_members WHERE member = r.oid) THEN 'it has more rights than to log in' WHEN NOT pg_catalog.pg_has_role(current_user, oid, 'USAGE') THEN 'the user Strata works as is no member of it' WHEN EXISTS (SELECT 1 FROM pg_catalog.pg_shdepend WHERE refclassid = 'pg_catalog.pg_authid'::pg_catalog.regclass AND refobjid = r.oid) THEN 'it owns something, or was given rights to something' ELSE '' END FROM pg_catalog.pg_roles r WHERE rolname = "
SERVICE_LEFT_OFF=0
MIGRATION_LEFT=0
PROGRAM_MAY_BE_OLDER=0
SERVICE_SHOULD_RUN=0
SERVICE_SHOULD_ENABLE=0
ADMINISTRATOR_PASSWORD=''
ADMINISTRATOR_PASSWORD_SET=0
SERVICE_ACCOUNT_CREATED=0
UNIT_APPLIED=0
HAD_OLD_UNIT=0
OLD_UNIT_TEXT=''
MIGRATION_MAY_HAVE_RUN=0
DATABASE_WAS_EMPTY=0
BACKUP_FILES=()
DATABASES=()
UNIT_TEMP=''
REDIS_ACL_TEMP=''
BACKUP_TEMP=''

TEMP_CONFIG=''
SEALING_DIR=''
TRIAL_DIR=''
PREVIOUS_CONFIG_TEMP=''
PROGRAM_SWITCH=0
PROGRAM_ROLLBACK=''
PROGRAM_HAD_OLD=0
CONFIG_APPLIED=0
HAD_OLD_CONFIG=0
OLD_CONFIG_TEXT=''
UPGRADE_APPS=''

usage() {
  cat <<'EOF'
Usage: sudo bash installer/install.sh [--check] [--release-dir DIR] [--allow-firewall-from WHO]

Installs or updates Strata on Debian or Ubuntu using apt and systemd.
Each step asks first and can be skipped. Secrets are read without echo.

  --check, --dry-run    ask nothing, change nothing, and say what a run would do
  --release-dir DIR     built release containing strata, apps/ and client/
  --allow-firewall-from WHO
                        let WHO reach Strata through ufw: any, an address or a network
                        such as 10.0.0.0/8; may be given again. Without it no firewall
                        rule is made, and the installer says what is reachable
  -h, --help            show this help
EOF
}

add_change() {
  CHANGE_LOG+=("$1")
}

warn() {
  printf 'Warning: %s\n' "$*" >&2
}

# Refuses to continue unless python3's PBKDF2-HMAC-SHA-256 agrees with the RFC 7677 example vector. Python is always started
# with -I: without it, it takes modules from the folder this was started in, and whoever writes there would be root.
assert_scram_self_check() {
  local result expected='SCRAM-SHA-256$4096:W22ZaJ0SNY7soEsUEjb6gQ==$WG5d8oPm3OtcPnkdi4Uo7BkeZkBFzpcXkuLmtbsT4qY=:wfPLwcE6nTWhTAmQ7tl2KeoiWGPlZqQxSrmfPwDl2dU='
  if ! command -v python3 >/dev/null 2>&1; then
    die 'python3 is needed to check and make PostgreSQL SCRAM-SHA-256 verifiers.'
  fi
  if ! result=$(python3 -I -c 'import base64,hashlib,hmac
salt=base64.b64decode("W22ZaJ0SNY7soEsUEjb6gQ==")
salted=hashlib.pbkdf2_hmac("sha256",b"pencil",salt,4096)
client=hmac.new(salted,b"Client Key",hashlib.sha256).digest()
stored=hashlib.sha256(client).digest()
server=hmac.new(salted,b"Server Key",hashlib.sha256).digest()
print("SCRAM-SHA-256$4096:%s$%s:%s" % (base64.b64encode(salt).decode(),base64.b64encode(stored).decode(),base64.b64encode(server).decode()))' 2>/dev/null); then
    die 'The PostgreSQL SCRAM-SHA-256 verifier self-check could not run with python3.'
  fi
  if [[ $result != "$expected" ]]; then
    die 'The PostgreSQL SCRAM-SHA-256 verifier self-check did not match RFC 7677; refusing to continue.'
  fi
}

# Whether a value is one or more printable ASCII characters without spaces (0x21 to 0x7E). In another language than C the
# range "!-~" follows that language's order and leaves out letters and digits, so C holds here, and only until this returns.
is_printable_ascii() {
  local LC_ALL=C
  [[ $1 =~ ^[!-~]+$ ]]
}

# Makes a SCRAM-SHA-256 password verifier with python3's hashlib and hmac; the password arrives on stdin.
make_scram_verifier() {
  local password=$1 verifier
  if ! is_printable_ascii "$password"; then
    die 'Database passwords must use only printable ASCII characters without spaces (0x21 to 0x7E): PostgreSQL normalizes other characters before hashing, so the SCRAM-SHA-256 verifier would not match.'
  fi
  if ! verifier=$(printf '%s' "$password" | python3 -I -c 'import sys,os,base64,hashlib,hmac
password=sys.stdin.buffer.read()
salt=os.urandom(16)
salted=hashlib.pbkdf2_hmac("sha256",password,salt,4096)
client=hmac.new(salted,b"Client Key",hashlib.sha256).digest()
stored=hashlib.sha256(client).digest()
server=hmac.new(salted,b"Server Key",hashlib.sha256).digest()
print("SCRAM-SHA-256$4096:%s$%s:%s" % (base64.b64encode(salt).decode(),base64.b64encode(stored).decode(),base64.b64encode(server).decode()))' 2>/dev/null); then
    die 'Could not compute a PostgreSQL SCRAM-SHA-256 verifier with python3.'
  fi
  if [[ ! $verifier =~ ^SCRAM-SHA-256\$4096:[A-Za-z0-9+/]+=*\$[A-Za-z0-9+/]+=*:[A-Za-z0-9+/]+=*$ ]]; then
    die 'The PostgreSQL SCRAM-SHA-256 verifier had an unexpected shape.'
  fi
  REPLY_VALUE=$verifier
}

# Makes a random password from URL-safe printable characters.
make_random_password() {
  local password
  if ! password=$(python3 -I -c 'import secrets; print(secrets.token_urlsafe(32))' 2>/dev/null); then
    die 'Could not generate a random password with python3.'
  fi
  if [[ ! $password =~ ^[A-Za-z0-9_-]{40,}$ ]]; then
    die 'The generated password had an unexpected shape.'
  fi
  REPLY_VALUE=$password
}

print_changes() {
  local item
  printf '\nChanges made by this run:\n'
  if ((${#CHANGE_LOG[@]} == 0)); then
    printf '  (none)\n'
  else
    for item in "${CHANGE_LOG[@]}"; do
      printf '  - %s\n' "$item"
    done
  fi
}

trim() {
  local text=$1
  text=${text#"${text%%[![:space:]]*}"}
  text=${text%"${text##*[![:space:]]}"}
  printf '%s' "$text"
}

cleanup_scratch() {
  if [[ -n ${PSQL_ERR_FILE:-} && -f $PSQL_ERR_FILE ]]; then
    rm -f -- "$PSQL_ERR_FILE" 2>/dev/null || true
  fi
  PSQL_ERR_FILE=''
  if [[ -n ${UNIT_TEMP:-} && -f $UNIT_TEMP ]]; then
    rm -f -- "$UNIT_TEMP" 2>/dev/null || true
  fi
  UNIT_TEMP=''
  if [[ -n ${REDIS_ACL_TEMP:-} && -f $REDIS_ACL_TEMP ]]; then
    rm -f -- "$REDIS_ACL_TEMP" 2>/dev/null || true
  fi
  REDIS_ACL_TEMP=''
  if [[ -n ${BACKUP_TEMP:-} && -f $BACKUP_TEMP ]]; then
    rm -f -- "$BACKUP_TEMP" 2>/dev/null || true
  fi
  BACKUP_TEMP=''
  if [[ -n ${PREVIOUS_CONFIG_TEMP:-} && -f $PREVIOUS_CONFIG_TEMP ]]; then
    rm -f -- "$PREVIOUS_CONFIG_TEMP" 2>/dev/null || true
  fi
  PREVIOUS_CONFIG_TEMP=''
  if [[ -n ${SEALING_DIR:-} && -d $SEALING_DIR ]]; then
    rm -rf -- "$SEALING_DIR" 2>/dev/null || true
  fi
  SEALING_DIR=''
  if [[ -n ${TRIAL_DIR:-} && -d $TRIAL_DIR ]]; then
    rm -rf -- "$TRIAL_DIR" 2>/dev/null || true
  fi
  TRIAL_DIR=''
}

runtime_changes_pending() {
  (( ! COMMITTED )) && { (( TRANSACTION )) || [[ -n $TEMP_CONFIG || -n $STAGED_PROGRAM || $PROGRAM_SWITCH -eq 1 || $CONFIG_APPLIED -eq 1 || $UNIT_APPLIED -eq 1 ]]; }
}

restore_old_unit() {
  local temp restore_ok=0
  if (( HAD_OLD_UNIT )); then
    temp="$UNIT_PATH.restore.$$.$RANDOM"
    if (umask 077; printf '%s' "$OLD_UNIT_TEXT" > "$temp") &&
       chown -h root:root -- "$temp" && chmod 0644 -- "$temp" &&
       mv -f -- "$temp" "$UNIT_PATH" &&
       systemctl daemon-reload >/dev/null 2>&1; then
      printf 'Restored the previous systemd unit.\n' >&2
      restore_ok=1
    else
      rm -f -- "$temp" 2>/dev/null || true
      warn "Could not restore the previous systemd unit $UNIT_PATH."
    fi
  else
    if rm -f -- "$UNIT_PATH" && systemctl daemon-reload >/dev/null 2>&1; then
      printf 'Removed the refreshed systemd unit.\n' >&2
      restore_ok=1
    else
      warn "Could not remove the systemd unit $UNIT_PATH."
    fi
  fi
  UNIT_APPLIED=0
  return $((1 - restore_ok))
}

# Puts the settings back that this run replaced, or removes them when there were none.
rollback_configuration() {
  local restore="$CONFIG_DIR/strata.conf.restore.$$.$RANDOM"
  if (( ! HAD_OLD_CONFIG )); then
    if ! rm -f -- "$CONFIG_PATH"; then warn 'Could not remove the new configuration file.'; return 1; fi
    printf 'Removed the new configuration file.\n' >&2
    return 0
  fi
  if (umask 077; printf '%s' "$OLD_CONFIG_TEXT" > "$restore") && protect_config_file "$restore" &&
     mv -f -- "$restore" "$CONFIG_PATH" && protect_config_file "$CONFIG_PATH"; then
    printf 'Rolled back the configuration file.\n' >&2
    return 0
  fi
  warn 'Could not roll back the configuration file.'
  return 1
}

# Moves the new program aside, where it can be looked at, and puts the one before it back in its place.
rollback_program() {
  local failed_program="$PROGRAM_DIR.failed"
  if [[ -d $PROGRAM_DIR && ! -L $PROGRAM_DIR ]]; then
    if ! remove_program_copy "$failed_program" || ! mv -- "$PROGRAM_DIR" "$failed_program"; then
      warn 'Could not move the failed new program aside; manual recovery is needed.'
      return 1
    fi
    printf 'Kept the failed new program at %s\n' "$failed_program" >&2
  fi
  if (( ! PROGRAM_HAD_OLD )); then return 0; fi
  if [[ -d $PROGRAM_ROLLBACK ]] && mv -- "$PROGRAM_ROLLBACK" "$PROGRAM_DIR"; then
    printf 'Restored the previous Strata program.\n' >&2
    return 0
  fi
  warn 'Could not restore the previous Strata program; manual recovery is needed.'
  return 1
}

# Removes the unit of a first install that failed.
rollback_new_unit() {
  systemctl disable --now "$SERVICE_NAME" >/dev/null 2>&1 || true
  if rm -f -- "$UNIT_PATH" && systemctl daemon-reload >/dev/null 2>&1; then
    printf 'Removed the newly installed systemd unit after the failed first start.\n' >&2
    return 0
  fi
  warn "Could not remove the new systemd unit $UNIT_PATH."
  return 1
}

# Puts the service that was there before in the state it had, unless the rollback failed or the database may have changed
# for the new version: then it stays off, at the next start of the computer too.
rollback_old_service() {
  local failed=$1
  if (( failed )); then
    warn "Not restarting the previous service because rollback was incomplete. It stays switched off until this installer is run again and finishes."
  elif (( MIGRATION_MAY_HAVE_RUN )); then
    warn "The new version may already have migrated the database, so the old Strata version was NOT started, and it stays switched off. Run this installer again with a repaired version, or restore the database from the backup, then: systemctl enable --now $SERVICE_NAME"
  else
    if (( SERVICE_WAS_ENABLED )) && ! systemctl enable "$SERVICE_NAME" >/dev/null 2>&1; then
      warn "Could not switch the previous Strata service on again; do it by hand: systemctl enable $SERVICE_NAME"
    fi
    if (( ! SERVICE_WAS_RUNNING )); then
      printf 'Left the previous Strata service stopped, as it was before this run.\n' >&2
    elif systemctl start "$SERVICE_NAME" >/dev/null 2>&1; then
      rm -f -- "$STATE_ROOT/$SERVING_MARK"
      printf 'Restarted the previous Strata service.\n' >&2
    else
      warn 'Could not restart the previous Strata service; inspect it manually.'
    fi
  fi
}

# Undoes, in order, what this run did to a service that is there or was made: settings, program, unit. The service's account
# stays: the folders it has are its own, and a number given to another account later would open them to that one.
rollback_runtime() {
  set +e
  local failed=0
  if (( SERVICE_TOUCHED )) && ! systemctl stop "$SERVICE_NAME" >/dev/null 2>&1; then
    warn 'Could not confirm that the new service stopped during rollback.'
    failed=1
  fi
  if (( CONFIG_APPLIED )); then rollback_configuration || failed=1; fi
  CONFIG_APPLIED=0
  if [[ -n $TEMP_CONFIG ]]; then rm -f -- "$TEMP_CONFIG" || failed=1; fi
  TEMP_CONFIG=''
  if (( PROGRAM_SWITCH )); then rollback_program || failed=1; fi
  PROGRAM_SWITCH=0
  PROGRAM_ROLLBACK=''
  if (( UNIT_APPLIED )); then restore_old_unit || failed=1; fi
  if (( SERVICE_REGISTERED_THIS_RUN )); then
    rollback_new_unit || failed=1
    SERVICE_REGISTERED_THIS_RUN=0
  elif (( TRANSACTION && EXISTING_SERVICE && SERVICE_TOUCHED )); then
    rollback_old_service "$failed"
  fi
  if (( MIGRATION_MAY_HAVE_RUN )); then
    if (( ${#BACKUP_FILES[@]} > 0 )); then
      warn "A database migration may have run. Backups are at: ${BACKUP_FILES[*]}"
    else
      warn 'A database migration may have run. No database backup was taken.'
    fi
  fi
  if (( SERVICE_ACCOUNT_CREATED )); then
    printf 'The account %s stays, for the folders below %s are its own; the next run uses it.\n' "$SERVICE_USER" "$STATE_ROOT" >&2
  fi
  if [[ -n $STAGED_PROGRAM && -d $STAGED_PROGRAM ]] && ! rm -rf -- "$STAGED_PROGRAM"; then
    warn "Could not remove staged program $STAGED_PROGRAM."
    failed=1
  fi
  STAGED_PROGRAM=''
  if (( failed )); then
    printf 'ROLLBACK INCOMPLETE: repair the paths above manually before starting Strata.\n' >&2
  fi
  set -e
}

# Says why the run stops, after undoing what it did. In a subshell it only says so and ends: the installer itself sees that
# the subshell failed and undoes everything once, where a subshell's rollback would be done a second time by the parent.
finish_failure() {
  local status=$1 message=$2
  trap - ERR INT TERM HUP
  set +e
  if (( BASH_SUBSHELL > 0 )); then
    printf '%s\n' "$message" >&2
    exit "$status"
  fi
  if runtime_changes_pending; then
    rollback_runtime
  fi
  cleanup_scratch
  set -e
  printf '\nInstaller stopped: %s\n' "$message" >&2
  print_changes >&2
  exit "$status"
}

die() {
  finish_failure 1 "$*"
}

on_error() {
  local status=$?
  finish_failure "$status" "a command failed (exit $status)."
}

ask_text() {
  # prompt default allow-empty clearable absolute-path
  local prompt=$1 default=${2-} allow_empty=${3:-0} clearable=${4:-0} absolute=${5:-0}
  local answer
  while :; do
    if [[ -n $default ]]; then
      IFS= read -r -p "$prompt [$default]: " answer || die 'Input ended.'
    else
      IFS= read -r -p "$prompt: " answer || die 'Input ended.'
    fi
    if [[ -z $answer ]]; then
      answer=$default
    else
      answer=$(trim "$answer")
    fi
    if (( clearable )) && [[ $answer == '-' ]]; then
      REPLY_VALUE=''
      return 0
    fi
    if (( ! allow_empty )) && [[ -z $answer ]]; then
      warn 'A value is needed.'
      continue
    fi
    if [[ $answer == *$'\n'* || $answer == *$'\r'* ]]; then
      warn 'Use one line.'
      continue
    fi
    if (( absolute )) && [[ -n $answer && $answer != /* ]]; then
      warn 'Give a full path.'
      continue
    fi
    REPLY_VALUE=$answer
    return 0
  done
}

ask_yes_no() {
  local prompt=$1 default=${2:-0} hint='[y/N]' answer
  if (( default )); then hint='[Y/n]'; fi
  while :; do
    IFS= read -r -p "$prompt $hint: " answer || die 'Input ended.'
    if [[ -z $answer ]]; then
      ANSWER=$default
    else
      case "${answer,,}" in
        y|yes) ANSWER=1 ;;
        n|no) ANSWER=0 ;;
        *) warn 'Answer yes or no.'; continue ;;
      esac
    fi
    return 0
  done
}

ask_choice() {
  local prompt=$1 choices_text=$2 default=$3 answer choice
  local -a choices
  read -r -a choices <<< "$choices_text"
  while :; do
    IFS= read -r -p "$prompt ($choices_text) [$default]: " answer || die 'Input ended.'
    if [[ -z $answer ]]; then answer=$default; fi
    answer=${answer,,}
    for choice in "${choices[@]}"; do
      if [[ $answer == "$choice" ]]; then
        REPLY_VALUE=$choice
        return 0
      fi
    done
    warn "Choose one of: $choices_text."
  done
}

ask_whole_number() {
  # prompt default least most blank-allowed
  local prompt=$1 default=$2 least=$3 most=$4 blank=${5:-0} value
  while :; do
    ask_text "$prompt" "$default" "$blank" "$blank" 0
    value=$REPLY_VALUE
    if (( blank )) && [[ -z $value ]]; then return 0; fi
    if [[ $value =~ ^[0-9]+$ ]] && (( 10#$value >= least && 10#$value <= most )); then
      REPLY_VALUE=$((10#$value))
      return 0
    fi
    warn "Give a whole number from $least to $most."
  done
}

ask_hidden_once() {
  local prompt=$1 answer
  IFS= read -r -s -p "$prompt: " answer || die 'Input ended.'
  printf '\n' >&2
  REPLY_VALUE=$answer
}

# Asks for the same new secret again and keeps it only when both entries match.
confirm_new_secret() {
  local first=$1 second
  ask_hidden_once 'the same again'
  second=$REPLY_VALUE
  if [[ $first != "$second" ]]; then warn 'The two values were not the same.'; return 1; fi
  REPLY_VALUE=$first
  return 0
}

ask_new_secret() {
  local prompt=$1 minimum=${2:-1} printable_only=${3:-0}
  local first
  while :; do
    ask_hidden_once "$prompt"
    first=$REPLY_VALUE
    if [[ -z $first ]]; then warn 'A value is needed.'; continue; fi
    if (( ${#first} < minimum )); then warn "Use at least $minimum characters."; continue; fi
    if [[ $first == *[[:cntrl:]]* ]]; then warn 'Use one line without control characters.'; continue; fi
    if [[ $first != "$(trim "$first")" ]]; then warn 'Do not start or end the value with spaces.'; continue; fi
    if (( printable_only )) && ! is_printable_ascii "$first"; then
      warn 'Use printable ASCII characters without spaces (0x21 to 0x7E).'
      continue
    fi
    if confirm_new_secret "$first"; then return 0; fi
  done
}

ask_secret_value() {
  # prompt current minimum allow-clear printable-only
  local prompt=$1 current=${2-} minimum=${3:-0} allow_clear=${4:-0} printable_only=${5:-0} first hint
  if (( printable_only )) && [[ -n $current ]] && ! is_printable_ascii "$current"; then
    warn 'The current value cannot be kept: use only printable ASCII characters without spaces (0x21 to 0x7E).'
    current=''
  fi
  while :; do
    if [[ -n $current ]]; then
      hint="$prompt [Enter keeps the current value"
      if (( allow_clear )); then hint="$hint; type - to clear"; fi
      hint="$hint]"
      ask_hidden_once "$hint"
      first=$REPLY_VALUE
      if [[ -z $first ]]; then REPLY_VALUE=$current; return 0; fi
      if [[ $first == '-' ]] && (( allow_clear )); then REPLY_VALUE=''; return 0; fi
    else
      hint="$prompt"
      if (( allow_clear )); then hint="$hint [blank leaves it empty]"; fi
      ask_hidden_once "$hint"
      first=$REPLY_VALUE
      if [[ -z $first ]] && (( allow_clear )); then REPLY_VALUE=''; return 0; fi
    fi
    if [[ -z $first ]]; then warn 'A value is needed.'; continue; fi
    if (( ${#first} < minimum )); then warn "Use at least $minimum characters."; continue; fi
    if [[ $first == *[[:cntrl:]]* ]] || [[ $first != "$(trim "$first")" ]]; then
      warn 'Use one line without control characters or surrounding spaces.'
      continue
    fi
    if (( printable_only )) && ! is_printable_ascii "$first"; then
      warn 'Use printable ASCII characters without spaces (0x21 to 0x7E).'
      continue
    fi
    if confirm_new_secret "$first"; then return 0; fi
  done
}

existing_value() {
  local key=$1 fallback=${2-}
  if [[ -n ${EXISTING[$key]+set} ]]; then
    printf '%s' "${EXISTING[$key]}"
  else
    printf '%s' "$fallback"
  fi
}

existing_bool() {
  local key=$1 fallback=$2 value
  value=$(existing_value "$key" '')
  if [[ -z $value ]]; then ANSWER=$fallback; return 0; fi
  case "${value,,}" in
    false|no|off|0) ANSWER=0 ;;
    *) ANSWER=1 ;;
  esac
}

is_loopback_address() {
  case "$1" in
    127.0.0.1|localhost|::1) return 0 ;;
    *) return 1 ;;
  esac
}

validate_database_name() {
  local name=$1 what=$2 LC_ALL=C
  if [[ ! $name =~ ^[a-z_][a-z0-9_]{0,62}$ ]]; then
    die "$what has to be a lower-case PostgreSQL name: letters, digits and underscores, at most 63 characters."
  fi
  if [[ $name == pg_* ]]; then
    die "$what cannot start with pg_: PostgreSQL reserves that prefix."
  fi
}

# Refuses a name libpq could read as connection settings (host=..., postgresql://...) or a tool as an option. The letters are
# those Strata's own database manager allows (src/databases/DatabaseNames.cpp), and "_" at the start.
validate_plain_database_name() {
  local name=$1 what=${2:-"A database of Strata's PostgreSQL user"} LC_ALL=C
  if [[ ! $name =~ ^[A-Za-z0-9_][A-Za-z0-9._-]{0,62}$ ]]; then
    die "$what has a name Strata never gives: $(printf '%q' "$name"). No backup was taken and nothing was updated: find out who made it, rename or remove it, and run this again."
  fi
}

# Checks an answer that names a database or role: the one the settings have may be any Strata takes, with capitals, dots and
# hyphens; another may have to be made here, and gets the stricter rule.
validate_answered_name() {
  local name=$1 setting=$2 what=$3
  if [[ $name == "$(existing_value "$setting" '')" ]]; then
    validate_plain_database_name "$name" "$what"
  else
    validate_database_name "$name" "$what"
  fi
}

# The database Strata's database manager keeps its own things in (ManagerDatabaseOf in src/databases/ManagerState.cpp), in
# REPLY_VALUE: the one name with spaces Strata gives, shortened as it does when PostgreSQL has no room for it.
manager_database_name() {
  local LC_ALL=C sum
  REPLY_VALUE="strata manager $1"
  if (( ${#REPLY_VALUE} > 63 )); then
    sum=$(printf '%s' "$REPLY_VALUE" | sha256sum)
    REPLY_VALUE="${REPLY_VALUE:0:54}_${sum:0:8}"
  fi
}

# Whether a name is one the database manager gives what it has not finished making, or was removing (MadeUpName in
# src/databases/DatabaseWork.cpp). Nobody's data is in it, and the manager clears it away by itself.
is_unfinished_database() {
  local LC_ALL=C
  [[ $1 =~ ^making\ [0-9a-f]{16}$ ]]
}

# Turns the hexadecimal digits PostgreSQL sent for one name back into the name, in REPLY_VALUE.
decode_hexadecimal_name() {
  local digits=$1 LC_ALL=C
  if [[ ! $digits =~ ^(0[1-9a-f]|[1-9a-f][0-9a-f])+$ ]]; then
    die 'PostgreSQL did not answer with a list of database names.'
  fi
  local escaped='' at
  for ((at = 0; at < ${#digits}; at += 2)); do escaped+="\\x${digits:at:2}"; done
  printf -v REPLY_VALUE '%b' "$escaped"
}

quote_identifier() {
  local name=$1
  REPLY_VALUE="\"${name//\"/\"\"}\""
}

quote_sql_literal() {
  local value=$1
  REPLY_VALUE="'${value//\'/\'\'}'"
}

default_sslmode_for_host() {
  local host=$1 current=${2-} previous=${3-}
  case "$current" in
    disable|allow|prefer|require|verify-ca|verify-full)
      if [[ -z $previous || ${previous,,} == "${host,,}" ]]; then printf '%s' "$current"; return 0; fi
      ;;
  esac
  if is_loopback_address "$host"; then
    printf 'prefer'
  else
    printf 'verify-full'
  fi
}

validate_redis_url() {
  local url=$1 scheme authority path host port_text database label rest inner
  if [[ -z $url ]]; then die 'A Redis address is needed when the servers share a Redis.'; fi
  if [[ $url =~ ^rediss?://[^/?#]*@ ]]; then
    die 'Redis address must not contain a user name or password; use redis_user and redis_password instead.'
  fi
  if [[ ! $url =~ ^(redis|rediss)://([^/?#]+)(/[^/?#]*)?$ ]]; then
    die 'Redis address must look like redis://host[:port][/database] or rediss://host[:port][/database], with no user name or password in it.'
  fi
  scheme=${BASH_REMATCH[1]}
  authority=${BASH_REMATCH[2]}
  path=${BASH_REMATCH[3]-}
  host=''
  port_text=''
  if [[ $authority == \[* ]]; then
    if [[ ! $authority =~ ^\[([0-9A-Fa-f:.]+)\](:([0-9]+))?$ ]]; then
      die 'Redis address brackets must hold an IPv6 address, with an optional port after the closing bracket.'
    fi
    inner=${BASH_REMATCH[1]}
    port_text=${BASH_REMATCH[3]-}
    if [[ $inner != *:* ]]; then die 'Redis address brackets must hold an IPv6 address.'; fi
    host="[$inner]"
  else
    if [[ $authority == *:* ]]; then
      if [[ ! $authority =~ ^([^:]+):([0-9]+)$ ]]; then
        die 'Redis address host and port must look like host:port.'
      fi
      authority=${BASH_REMATCH[1]}
      port_text=${BASH_REMATCH[2]}
    fi
    rest=$authority
    while :; do
      label=${rest%%.*}
      if [[ ! $label =~ ^[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?$ ]]; then
        die 'Redis address host must be a host name, an IPv4 address or a bracketed IPv6 address.'
      fi
      if [[ $rest == *.* ]]; then rest=${rest#*.}; else break; fi
    done
    host=$authority
  fi
  if [[ -n $port_text ]]; then
    if [[ ${#port_text} -gt 5 || ! $port_text =~ ^[0-9]+$ ]] || (( 10#$port_text < 1 || 10#$port_text > 65535 )); then
      die 'Redis address port must be a whole number from 1 to 65535.'
    fi
  fi
  if [[ -n $path ]]; then
    database=${path#/}
    if [[ ! $database =~ ^(0|[1-9][0-9]?)$ ]] || (( 10#$database > 15 )); then
      die 'Redis address database must be a whole number from 0 to 15.'
    fi
  fi
  if [[ $scheme == redis ]]; then
    case "${host,,}" in
      localhost|127.0.0.1|'[::1]') ;;
      *) die "redis:// is only allowed for this computer (localhost, 127.0.0.1 or [::1]); use rediss:// for another computer such as $host." ;;
    esac
  fi
}

# What this run is, by what is there (each 0 or 1): a first one, an update, or one after a run that did not finish.
run_kind() {
  local config=$1 program=$2 service=$3 account=$4 state=$5
  if (( config || program || service )); then
    printf 'update'
  elif (( account || state )); then
    printf 'again'
  else
    printf 'first'
  fi
}

# Whether a unit in this state served, or would if it could: one systemd starts again and again, or gave up on, was not
# stopped by anybody.
unit_was_serving() {
  case "$1" in
    active|activating|reloading|refreshing|failed) return 0 ;;
    *) return 1 ;;
  esac
}

# The state systemd gives the service: active, activating, inactive, failed and a few more.
service_state() {
  systemctl show --property=ActiveState --value "$SERVICE_NAME" 2>/dev/null || true
}

# Notes whether the service serves, starts with the computer, and was left switched off by a run that did not finish. One
# such a run stopped did not serve since, though systemd still calls it failed: its version may be older than its database.
find_service_state() {
  local state
  state=$(service_state)
  if unit_was_serving "$state"; then SERVICE_WAS_RUNNING=1; fi
  if systemctl is-enabled --quiet "$SERVICE_NAME" 2>/dev/null; then SERVICE_WAS_ENABLED=1; fi
  if [[ -f $STATE_ROOT/$SERVING_MARK ]]; then SERVICE_LEFT_OFF=1; fi
  if (( SERVICE_LEFT_OFF && ! SERVICE_WAS_ENABLED )) && [[ $state == failed ]]; then SERVICE_WAS_RUNNING=0; fi
}

# Whether to offer a new program: there is none, a release was named, or an update left one that may be older than the database.
new_program_is_due() {
  if (( MIGRATION_LEFT )); then
    printf '%s Give the repaired release.\n' "$OLDER_PROGRAM"
    return 0
  fi
  (( ! EXISTING_PROGRAM )) || [[ -n $RELEASE_INPUT ]]
}

# Decides whether the service runs after this run, and with the computer: a new one does, one that serves goes on as it was,
# and for one that is off the operator is asked, with yes as the default when it was an unfinished run that left it so.
decide_service_start() {
  SERVICE_SHOULD_RUN=1
  SERVICE_SHOULD_ENABLE=1
  if (( MIGRATION_LEFT && ! DO_STRATA )); then
    printf '%s Start it only when the backup of before that update has been put back.\n' "$OLDER_PROGRAM"
    ask_yes_no 'Start the program that is here all the same?' 0
    SERVICE_SHOULD_RUN=$ANSWER
    SERVICE_SHOULD_ENABLE=$ANSWER
    PROGRAM_MAY_BE_OLDER=$((! ANSWER))
    return 0
  fi
  if (( ! EXISTING_SERVICE )); then return 0; fi
  if (( SERVICE_LEFT_OFF )); then printf 'Strata served before an earlier run, which did not finish and switched it off.\n'; fi
  if (( ! SERVICE_WAS_RUNNING || (SERVICE_LEFT_OFF && ! SERVICE_WAS_ENABLED) )); then
    ask_yes_no 'Start Strata after this, and with this computer from now on?' "$SERVICE_LEFT_OFF"
    if (( ANSWER )); then return 0; fi
  fi
  SERVICE_SHOULD_RUN=$SERVICE_WAS_RUNNING
  SERVICE_SHOULD_ENABLE=$SERVICE_WAS_ENABLED
}

# Whether the database this run is about has no administrator with a password of their own. One that cannot be asked has none when
# this run is to make it, and else counts as one that has.
administrator_has_no_password() {
  local db_host db_port db_user db_pass db_ssl db_name db_filter
  read_backup_connection
  PSQL_BIN=$(command -v psql || true)
  if [[ -z $PSQL_BIN || -z $db_name || -z $db_user ]]; then return 1; fi
  validate_plain_database_name "$db_user" 'The Strata PostgreSQL user'
  validate_plain_database_name "$db_name" 'db_name'
  if ! run_psql "$db_user" "$db_pass" "$db_name" "$ADMINISTRATOR_QUESTION" "$db_ssl" "$db_host" "$db_port"; then return $((! DO_POSTGRES)); fi
  [[ $(trim "$PSQL_OUT") == t ]]
}

# Asks for the password of Strata's administrator, where this run starts a server with one database: with yes as the default
# until there is one. A new database lets nobody in without it but with a code, which stands in the journal.
read_administrator_password() {
  local default=0
  if (( ! SERVICE_SHOULD_RUN )) || [[ -n $(effective_setting dbfilter '') ]]; then return 0; fi
  if (( ! EXISTING_SERVICE )); then
    default=1
  elif administrator_has_no_password; then
    printf "Strata's administrator has no password of their own yet.\n"
    default=1
  fi
  ask_yes_no "Set the password of Strata's administrator (login admin) now?" "$default"
  if (( ! ANSWER )); then return 0; fi
  ask_new_secret "Password for Strata's administrator, login admin (hidden, at least 12 characters)" 12
  ADMINISTRATOR_PASSWORD=$REPLY_VALUE
}

# Says how to log in the first time.
show_first_login() {
  local as_service=''
  if [[ -n $(effective_setting dbfilter '') ]]; then
    printf "\nTo begin, make a database in the database manager. It asks for the master password, and for the login and password of the new database's administrator.\n"
    printf 'Its address has a key in it, another at each start. As root:\n  cat %s/database-manager.txt\n' "$(effective_setting data_dir "$STATE_ROOT/data")"
  elif (( ADMINISTRATOR_PASSWORD_SET )); then
    printf '\nLog in as admin with the password you gave.\n'
  else
    if (( HAS_SERVICE_ACCOUNT )); then
      as_service="runuser -u $SERVICE_USER -- "
      if command -v sudo >/dev/null 2>&1; then as_service="sudo -u $SERVICE_USER "; fi
    fi
    printf '\nLog in as admin. When that login has no password yet, or nobody knows it, set one; it is asked for and does not show:\n'
    printf '  %s%s/strata passwd admin -c %s\n' "$as_service" "$PROGRAM_DIR" "$CONFIG_PATH"
  fi
}

find_existing_installation() {
  local owner group mode account=0 state=0
  if [[ -L $STATE_ROOT ]]; then die "Refusing a symbolic-link state folder: $STATE_ROOT"; fi
  if [[ -e $STATE_ROOT && ! -d $STATE_ROOT ]]; then die "The state folder is not a directory: $STATE_ROOT"; fi
  if (( DRY_RUN == 0 )) && [[ -d $STATE_ROOT ]]; then
    read -r owner group mode < <(stat -c '%u %g %a' -- "$STATE_ROOT")
    if [[ $owner != 0 ]] || (( (8#$mode & 0022) != 0 )); then
      die "The state folder $STATE_ROOT must be owned by root and not writable by group or other before it is read."
    fi
  fi
  if [[ -L $CONFIG_PATH ]]; then die "Refusing a symbolic-link configuration: $CONFIG_PATH"; fi
  if [[ -L $PROGRAM_DIR ]]; then die "Refusing a symbolic-link program folder: $PROGRAM_DIR"; fi
  if [[ -L $UNIT_PATH ]]; then die "Refusing a symbolic-link systemd unit: $UNIT_PATH"; fi
  if [[ -f $CONFIG_PATH ]]; then EXISTING_CONFIG=1; fi
  if [[ -d $PROGRAM_DIR ]]; then EXISTING_PROGRAM=1; fi
  if [[ -f $UNIT_PATH ]]; then EXISTING_SERVICE=1; fi
  if [[ -d $STATE_ROOT ]]; then state=1; fi
  if getent passwd "$SERVICE_USER" >/dev/null 2>&1; then account=1; fi
  RUN_KIND=$(run_kind "$EXISTING_CONFIG" "$EXISTING_PROGRAM" "$EXISTING_SERVICE" "$account" "$state")
  if (( EXISTING_SERVICE )) && command -v systemctl >/dev/null 2>&1; then
    find_service_state
  fi
  # One that serves all the same was started by somebody who put the backup back.
  if (( ! SERVICE_WAS_RUNNING )) && [[ -f $STATE_ROOT/$MIGRATION_MARK ]]; then MIGRATION_LEFT=1; fi
  if (( EXISTING_CONFIG )) && [[ -r $CONFIG_PATH ]]; then
    read_existing_config
    EXISTING_ADMIN_HASH=$(existing_value admin_passwd '')
  fi
}

# Reads the [options] of the present settings into EXISTING as Strata reads them (src/basics/ConfigFile.cpp): an indented
# line goes on with the list above it, and None, or False where no yes or no is asked for, is a value left out.
read_existing_config() {
  local line trimmed in_options=0 key=''
  EXISTING=()
  while IFS= read -r line || [[ -n $line ]]; do
    line=${line#$'\xef\xbb\xbf'}
    trimmed=$(trim "$line")
    if [[ -z $trimmed || $trimmed == \#* || $trimmed == \;* ]]; then continue; fi
    if [[ $line == [[:blank:]]* ]]; then
      if (( in_options )) && [[ -n $key ]]; then EXISTING[$key]+=$trimmed; fi
    elif is_options_header "$trimmed"; then
      in_options=$ANSWER
      key=''
    elif (( in_options )) && read_setting_name "$trimmed"; then
      key=$REPLY_VALUE
      EXISTING[$key]=$(trim "${trimmed#*[=:]}")
    fi
  done < "$CONFIG_PATH"
  for key in "${!EXISTING[@]}"; do
    case "$key:${EXISTING[$key]}" in
      list_db:False|https:False) ;;
      *:None|*:False) EXISTING[$key]='' ;;
    esac
  done
}

# Whether a line names a section; ANSWER is 1 when that is [options].
is_options_header() {
  local name
  if [[ ! $1 =~ ^\[(.+)\]$ ]]; then return 1; fi
  name=$(trim "${BASH_REMATCH[1]}")
  ANSWER=0
  if [[ ${name,,} == options ]]; then ANSWER=1; fi
}

# Puts the name of the setting a line gives, in small letters, into REPLY_VALUE.
read_setting_name() {
  local name
  if [[ ! $1 =~ ^([^=:]+)[=:] ]]; then return 1; fi
  name=$(trim "${BASH_REMATCH[1]}")
  REPLY_VALUE=${name,,}
}

validate_root_only_ancestors() {
  if ! is_root_only_path "$1"; then die "$2 $REPLY_VALUE"; fi
}

# Whether a path and every folder above it are there, no link, root's, and not writable by others; else why not in REPLY_VALUE.
is_root_only_path() {
  local path=$1 current='' part owner mode
  local -a parts
  IFS=/ read -r -a parts <<< "${path#/}"
  for part in "${parts[@]}"; do
    current="$current/$part"
    REPLY_VALUE="path cannot contain a symbolic link: $current"
    if [[ -L $current ]]; then return 1; fi
    REPLY_VALUE="path does not exist: $current"
    if [[ ! -e $current ]]; then return 1; fi
    read -r owner mode < <(stat -c '%u %a' -- "$current")
    REPLY_VALUE="path component must be root-owned and not writable by group or other: $current"
    if [[ $owner != 0 ]] || (( (8#$mode & 0022) != 0 )); then return 1; fi
  done
  REPLY_VALUE=''
}

manifest_path_valid() {
  local rel=$1 segment
  case "$rel" in
    ''|/*|*\\*|*/|*//*|*[[:cntrl:]]*) return 1 ;;
  esac
  local -a parts
  IFS=/ read -r -a parts <<< "$rel"
  for segment in "${parts[@]}"; do
    case "$segment" in
      ''|.|..) return 1 ;;
    esac
  done
  return 0
}

# Stops the run for a release others than root can change. A dry run goes on and keeps the first reason in RELEASE_OPEN.
refuse_open_release() {
  if (( ! DRY_RUN )); then die "$1"; fi
  RELEASE_OPEN=${RELEASE_OPEN:-$1}
}

# The full path of the release folder, in REPLY_VALUE, once nobody but root can change it or swap a folder above it.
resolve_release_folder() {
  local input=$1
  if [[ -z $input ]]; then die 'Name the built release folder.'; fi
  if [[ -L $input ]]; then die "Release folder cannot be a symbolic link: $input"; fi
  if [[ ! -d $input ]]; then die "Release folder not found: $input"; fi
  input=$(cd -- "$input" && pwd -P) || die "Cannot resolve release folder: $input"
  if ! is_root_only_path "$input"; then
    refuse_open_release "Whoever can change the release folder can have root run anything, so it and all above it must be root's alone. Release folder $REPLY_VALUE. Copy the release as root, for example: sudo cp -r RELEASE /opt/strata-release"
  fi
  REPLY_VALUE=$input
}

# Refuses a file or folder of a release that is a link, neither file nor folder, has a second name, or is not root's alone.
# Asked with the shell's own tests and numbers: the words stat has for a kind of file are translated and differ when it is empty.
assert_release_entry() {
  local entry=$1 owner mode links
  if [[ -L $entry ]]; then die "Release cannot contain symbolic links: $entry"; fi
  if [[ ! -f $entry && ! -d $entry ]]; then die "Release contains a non-regular entry: $entry"; fi
  read -r owner mode links < <(stat -c '%u %a %h' -- "$entry")
  if [[ -f $entry && $links != 1 ]]; then die "Release cannot contain a file with $links hard links: $entry"; fi
  if [[ $owner != 0 ]]; then refuse_open_release "Release entries must be owned by root: $entry"; fi
  if (( (8#$mode & 0022) != 0 )); then refuse_open_release "Release entry must not be writable by group or other: $entry"; fi
}

# Fills RELEASE_FILES with the files of a release that are copied: the program, the libraries beside it, apps and client.
select_release_files() {
  local full=$1 entry rel
  RELEASE_FILES=()
  while IFS= read -r -d '' entry; do
    rel=${entry#"$full"/}
    if ! manifest_path_valid "$rel"; then die "Release entry has an unsafe path: $(printf '%q' "$rel")"; fi
    assert_release_entry "$entry"
    if [[ ! -f $entry ]]; then continue; fi
    case "$rel" in
      strata|apps/*|client/*) RELEASE_FILES+=("$rel") ;;
      */*) ;;
      *.so|*.so.*) RELEASE_FILES+=("$rel") ;;
    esac
  done < <(find -P "$full" -mindepth 1 -print0)
  for rel in strata strata.sha256; do
    if [[ ! -f $full/$rel ]]; then die "Release has no $rel: $full"; fi
  done
  if [[ ! -d $full/apps ]]; then die "Release has no apps folder: $full"; fi
  if [[ -f $full/client/dist/index.html ]]; then
    RELEASE_CLIENT_REL='client/dist'
  elif [[ -f $full/client/index.html ]]; then
    RELEASE_CLIENT_REL='client'
  else
    die "Release client folder has neither client/dist/index.html nor client/index.html: $full"
  fi
}

# Reads the hash of every file from the release's own list, in small letters, into RELEASE_HASHES.
read_release_hashes() {
  local list=$1 line listed
  RELEASE_HASHES=()
  while IFS= read -r line || [[ -n $line ]]; do
    line=${line%$'\r'}
    if [[ $line =~ ^[[:space:]]*$ ]]; then continue; fi
    if [[ ! $line =~ ^([0-9a-fA-F]{64})\ [\ *](.+)$ ]]; then
      die "Each line of $list must be '<64 hexadecimal digits>  <relative path>'."
    fi
    listed=${BASH_REMATCH[2]}
    while [[ $listed == ./* ]]; do listed=${listed#./}; done
    if ! manifest_path_valid "$listed"; then die "Release hash list has an invalid relative path: $(printf '%q' "$listed")"; fi
    if [[ -n ${RELEASE_HASHES[$listed]+x} ]]; then die "Release hash list names $listed twice."; fi
    RELEASE_HASHES[$listed]=${BASH_REMATCH[1],,}
  done < "$list"
}

# Checks that a built release is whole, that its list names exactly the files that are copied, and that each has its hash.
get_release_layout() {
  local full rel hash
  local -A copied=()
  resolve_release_folder "$1"
  full=$REPLY_VALUE
  select_release_files "$full"
  read_release_hashes "$full/strata.sha256"
  for rel in "${RELEASE_FILES[@]}"; do
    copied[$rel]=1
    if [[ -z ${RELEASE_HASHES[$rel]+x} ]]; then die "Release hash list $full/strata.sha256 does not list $rel."; fi
    hash=$(sha256sum < "$full/$rel") || die "Could not hash release file $rel."
    if [[ ${hash%% *} != "${RELEASE_HASHES[$rel]}" ]]; then
      die "Release file $rel does not match its SHA-256 in $full/strata.sha256."
    fi
  done
  for rel in "${!RELEASE_HASHES[@]}"; do
    if [[ -z ${copied[$rel]+x} ]]; then die "Release hash list $full/strata.sha256 lists $rel, which is not copied from the release."; fi
  done
  RELEASE_ROOT=$full
}

# The libraries a program needs and its loader does not find, one on each line.
missing_libraries() {
  LC_ALL=C ldd "$1" 2>/dev/null | awk '$2 == "=>" && $3 == "not" { print $1 }' | sort -u
}

# The package of the distribution a library comes in, or nothing for one this installer does not know.
library_package() {
  if [[ $1 == libpq.so.5 ]]; then
    printf 'libpq5'
  elif [[ $1 =~ ^libicu[a-z0-9]+\.so\.([0-9]+)$ ]]; then
    printf 'libicu%s' "${BASH_REMATCH[1]}"
  fi
}

# Fills PACKAGES with the packages of the libraries a program lacks here: a computer without PostgreSQL has no libpq yet.
plan_library_packages() {
  local library package
  local -A chosen=()
  PACKAGES=()
  while IFS= read -r library; do
    if [[ -z $library ]]; then continue; fi
    package=$(library_package "$library")
    if [[ -z $package ]]; then die "The release's program needs the library $library, which is not on this computer. It must lie beside the program in the release."; fi
    if [[ -z ${chosen[$package]-} ]]; then PACKAGES+=("$package"); fi
    chosen[$package]=1
  done < <(missing_libraries "$1")
}

# Looks through a release and tries its program, after installing, when the operator agrees, the libraries it lacks.
check_release() {
  get_release_layout "$1"
  plan_library_packages "$RELEASE_ROOT/strata"
  if (( ${#PACKAGES[@]} > 0 )); then
    ask_yes_no "Strata's program needs these packages of the distribution, which are not here: ${PACKAGES[*]}. Install them now?" 1
    if (( ! ANSWER )); then die 'Without these packages the program cannot start, so it cannot be tried and nothing was changed.'; fi
    apt_update_once
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${PACKAGES[@]}" ||
      die "The packages ${PACKAGES[*]} could not be installed. When apt does not know one, the release was built on another release of the distribution; build it on this one."
    add_change "Installed ${PACKAGES[*]} with apt, which Strata's program needs"
  fi
  assert_release_runs "$RELEASE_ROOT/strata"
}

# Has the release's program write a settings file and seal a throwaway password, before anything is changed: a library it
# lacks, or an OpenSSL without Argon2, is found out here and not by a service that cannot start. Not as root where another
# account can reach the program.
assert_release_runs() {
  local exe=$1 trial output
  local -a as_nobody=()
  TRIAL_DIR=$(mktemp -d) || die 'Could not create a temporary folder.'
  trial=$TRIAL_DIR/trial.conf
  if (( EUID == 0 )) && runuser -u nobody -- test -x "$exe"; then
    chown nobody -- "$TRIAL_DIR"
    as_nobody=(setsid --wait runuser -u nobody --)
  fi
  # review: OpenSSL is looked for beside the program (its run path in CMakeLists.txt) and only then in the system.
  if ! output=$(cd / && ${as_nobody[@]+"${as_nobody[@]}"} "$exe" config "$trial" 2>&1) ||
     ! output=$(cd / && printf 'a-password-for-the-trial\na-password-for-the-trial\n' | ${as_nobody[@]+"${as_nobody[@]}"} "$exe" master-password -c "$trial" 2>&1); then
    die "The release's program does not work on this computer, so Strata was not set up. It has to be built on this release of the distribution, and needs OpenSSL 3.2 or newer: Debian 13 and Ubuntu 26.04 have one, before them libssl.so.3 and libcrypto.so.3 must lie beside the program. It said: ${output:0:600}"
  fi
  if ! grep -q 'apps_allowed' -- "$trial"; then
    die 'This release does not know apps_allowed, the list of the libraries it may load, so it would load any it finds. This installer sets up only a release that has it.'
  fi
  rm -rf -- "$TRIAL_DIR"
  TRIAL_DIR=''
}

# The list the present server reads: what apps_allowed names, or apps.allowed beside the settings.
present_apps_list() {
  local list
  list=$(existing_value apps_allowed '')
  list=${list:-apps.allowed}
  if [[ $list != /* ]]; then list=$CONFIG_DIR/$list; fi
  printf '%s' "$list"
}

# Reads into OWN_APPS, each "<hash>  <file>", what the present list allows and the new release does not bring: the apps the
# operator added with `strata apps allow`, so that no update takes them away.
read_own_apps() {
  local list line LC_ALL=C
  OWN_APPS=()
  list=$(present_apps_list)
  if [[ ! -e $list && ! -L $list ]]; then return 0; fi
  validate_root_only_ancestors "$list" 'The list of allowed apps'
  if [[ ! -f $list ]]; then die "The list of allowed apps is not a regular file: $list"; fi
  while IFS= read -r line || [[ -n $line ]]; do
    line=$(trim "$line")
    if [[ -z $line || $line == \#* ]]; then continue; fi
    if [[ ! $line =~ ^([0-9a-fA-F]{64})\ [\ *]([^[:cntrl:]]*[/\\])?([^/\\[:cntrl:]]+)$ ]]; then
      die "Each line of $list must be what sha256sum writes, '<64 hexadecimal digits>  <file>', not $(printf '%q' "$line")."
    fi
    if [[ ${BASH_REMATCH[3]} != *.so || -n ${RELEASE_HASHES[apps/${BASH_REMATCH[3]}]+x} ]]; then continue; fi
    OWN_APPS+=("${BASH_REMATCH[1],,}  ${BASH_REMATCH[3]}")
  done < "$list"
}

# Prints the hash and name of a library as a line of the list.
library_line() {
  printf '%s  %s' "$(sha256sum < "$1" | awk '{print $1}')" "${1##*/}"
}

# Checks, before anything is changed, that the new program can load what the present one does: the server loads only the
# libraries a list names with their hashes, and does not start when an installed app is missing.
plan_allowed_apps() {
  local file line own listed
  existing_bool apps_trust_folder 0
  if (( ANSWER )); then
    die "apps_trust_folder in $CONFIG_PATH has the server load every library it finds, which an installed server must not. Remove that line, list your own apps with their hashes in $(present_apps_list), and run this again."
  fi
  read_own_apps
  for file in "$PROGRAM_DIR"/apps/*.so; do
    if [[ ! -f $file || -n ${RELEASE_HASHES[apps/${file##*/}]+x} ]]; then continue; fi
    own=0
    line=$(library_line "$file")
    for listed in ${OWN_APPS[@]+"${OWN_APPS[@]}"}; do if [[ $listed == "$line" ]]; then own=1; fi; done
    if (( ! own )); then
      die "The new release does not bring this app, and no list allows it as it is now, so the update would take it away: $(printf '%q' "$file"). To keep it, add this line to $(present_apps_list): $(printf '%q' "$line"). Otherwise uninstall the app, remove the file, and run this again."
    fi
  done
  if (( EXISTING_CONFIG )) && [[ $(existing_value apps_allowed '') != "$PROGRAM_DIR/apps.allowed" || $(existing_value pg_path '') != "$(postgres_programs)" ]]; then
    CONFIG_DIRTY=1
  fi
}

# Writes the list of the libraries the server may load into the staged program, so that it is switched and rolled back with it:
# the release's apps, whose hashes were checked, and the operator's own, whose files come along from the present program.
write_allowed_apps() {
  # review: whatever stands in this list runs inside the server; only checked hashes and lines of root's present list go in.
  local stage=$1 rel line name present
  {
    printf '# The libraries this server may load as apps: those of the release, and what the list before allowed besides.\n'
    for rel in "${RELEASE_FILES[@]}"; do
      if [[ $rel =~ ^apps/[^/]+\.so$ ]]; then printf '%s  %s\n' "${RELEASE_HASHES[$rel]}" "${rel#apps/}"; fi
    done
    for line in ${OWN_APPS[@]+"${OWN_APPS[@]}"}; do printf '%s\n' "$line"; done
  } > "$stage/apps.allowed"
  add_change "Listed the app libraries Strata may load in $PROGRAM_DIR/apps.allowed"
  for line in ${OWN_APPS[@]+"${OWN_APPS[@]}"}; do
    name=${line:66}
    present=$PROGRAM_DIR/apps/$name
    if [[ -f $present && ! -e $stage/apps/$name ]]; then # its hash was checked by plan_allowed_apps, and the server does again
      cp -- "$present" "$stage/apps/$name"
      add_change "Kept the app $name, which is not part of this release"
    fi
  done
}

# The folder with the pg_dump and pg_restore the server starts for backups (pg_path): the one the settings name while it has
# them, or that of the newest PostgreSQL here. Nothing when there is none that root alone can change.
postgres_programs() {
  local folder tool
  while IFS= read -r folder; do
    if [[ $folder != /* ]] || ! is_root_only_path "$folder"; then continue; fi
    for tool in "$folder/pg_dump" "$folder/pg_restore"; do
      if [[ ! -x $tool ]]; then continue 2; fi
      if [[ -L $tool ]]; then tool=$(readlink -f -- "$tool"); fi # as in Debian's /usr/bin: what it leads to is asked about
      if ! is_root_only_path "$tool"; then continue 2; fi
    done
    printf '%s' "$folder"
    return 0
  done < <(existing_value pg_path ''; printf '\n'; printf '%s\n' "$POSTGRES_ROOT"/*/bin | sort -rV; printf '/usr/bin\n')
}

# The dry run's part about PostgreSQL and Redis.
show_dry_run_databases() {
  printf '\n1. PostgreSQL (optional):\n'
  printf '   Would ask whether to install distribution packages or use an existing server.\n'
  printf '   Debian/Ubuntu apt would install postgresql and postgresql-client only after yes.\n'
  printf '   Requires python3 for a local RFC 7677-checked SCRAM-SHA-256 verifier and self-check.\n'
  printf '   Would use the chosen db_sslmode for administrator and application connections;\n'
  printf '   a remote host defaults to verify-full. psql passwords would be exported only\n'
  printf '   inside a subshell that execs psql; stderr stays apart from the answer.\n'
  printf '   Would warn when PostgreSQL is older than the last release that closed known holes.\n'
  printf '   Would create role strata with LOGIN, CREATEDB only when dbfilter or list_db\n'
  printf '   needs it, never a superuser, and for one database a database owned by that\n'
  printf '   role with PUBLIC CONNECT and public-schema CREATE revoked.\n'
  printf '   With a database manager (dbfilter and list_db) and no db_restore_user in the settings,\n'
  printf '   on an update too, would create role strata_restore, as which backups are brought back:\n'
  printf '   LOGIN and no other right, a random password, a temp_file_limit, and nothing in the log.\n'
  printf '\n2. Redis (optional):\n'
  printf '   Would ask whether to set up or change shared Redis settings, then whether\n'
  printf '   the servers share a Redis. If yes, would ask for redis_url, redis_user,\n'
  printf '   redis_password (hidden) and redis_ca_file, checking that redis:// is only\n'
  printf '   used for this computer and that the database is 0 to 15. It would also ask\n'
  printf '   whether to install redis-server through apt; one that is already here is never\n'
  printf '   changed, for other programs may use it. If installed here, Redis 6+ is\n'
  printf '   required and it is configured with an ACL user strata, a generated password,\n'
  printf '   the default user disabled, no command allowed but those for sending and hearing\n'
  printf '   messages on the channels strata:*, and the address redis://127.0.0.1:6379/0.\n'
  printf '   The four settings would be written only when Redis is shared; otherwise\n'
  printf '   they would be left out or removed.\n'
}

runs_as_root() {
  (( EUID == 0 ))
}

# Tries the release's program in a dry run. Root never starts one that others can change, not even to look up its libraries,
# for ldd may run it.
try_release_in_dry_run() {
  if [[ -n $RELEASE_OPEN ]]; then
    printf '   A real run would stop here: %s\n' "$RELEASE_OPEN"
    if runs_as_root; then
      printf '   So its program was not started either: whoever can change it could have root run anything.\n'
      return 0
    fi
  fi
  plan_library_packages "$RELEASE_ROOT/strata"
  if (( ${#PACKAGES[@]} > 0 )); then
    printf '   Would ask to install the packages its program needs: %s, and then try it\n' "${PACKAGES[*]}"
  else
    assert_release_runs "$RELEASE_ROOT/strata"
    printf '   The program of the release starts here, seals a password and knows apps_allowed.\n'
  fi
}

# The dry run's part about the program: with --release-dir the release is looked through and its program tried.
show_dry_run_program() {
  printf '\n3. Strata program:\n'
  if [[ -n $RELEASE_INPUT ]]; then
    get_release_layout "$RELEASE_INPUT"
    printf '   Release checked: %s (layout valid)\n' "$(basename "$RELEASE_ROOT")"
    printf '   Would require a root-owned release with no symlinks or hard links and pinned\n'
    printf '   SHA-256 hashes in strata.sha256, then copy its listed strata, runtime shared\n'
    printf '   libraries, apps/ and client/ to %s\n' "$PROGRAM_DIR"
    printf '   Client folder in configuration would be %s/%s\n' "$PROGRAM_DIR" "$RELEASE_CLIENT_REL"
    try_release_in_dry_run
  else
    printf '   Would ask for a built release folder and copy it to %s\n' "$PROGRAM_DIR"
  fi
  printf '   Would list the app libraries of the release with their hashes in apps.allowed there, the\n'
  printf '   only ones Strata may load, together with those of your own the present list allows.\n'
  printf '   On update, the old copy would be kept beside it as %s.previous\n' "$PROGRAM_DIR"
  printf '   until the new service starts successfully.\n'
}

# The dry run's part about the settings, the service and an update.
show_dry_run_service() {
  printf '\n4. Configuration:\n'
  printf '   Would ask each value with a default and write %s\n' "$CONFIG_PATH"
  printf '   owned by root with group %s, mode 0640; only root and the service account may read it.\n' "$SERVICE_GROUP"
  printf '   addons_path and client_dir must be inside the root-owned program folder.\n'
  printf '   Secrets would be read hidden and never printed. The master password would\n'
  printf '   be sealed by: strata master-password -c <temporary configuration>\n'
  printf '   Database passwords must be printable ASCII without spaces (0x21 to 0x7E).\n'
  printf '   Settings written: db_host, db_port, db_user, db_password, db_sslmode,\n'
  printf '   db_name, dbfilter, list_db, db_restore_user, db_restore_password, pg_path,\n'
  printf '   http_interface, http_port, https, certificate, certificate_key, acme_directory,\n'
  printf '   acme_names, acme_email, acme_agree_terms,\n'
  printf '   data_dir, files_dir, secrets_dir, addons_path, apps_allowed, client_dir, admin_passwd,\n'
  printf '   limit_time_real, limit_memory_mb, max_cron_threads, sentry_dsn, monitor_url,\n'
  printf '   monitor_key, monitor_name; redis_url, redis_user, redis_password and\n'
  printf '   redis_ca_file only when the servers share a Redis.\n'
  printf '\n5. Service:\n'
  printf '   Would require system user/group %s (no login shell, no other group members, no root) and %s\n' "$SERVICE_USER" "$UNIT_PATH"
  printf '   running at boot: %s/strata serve -c %s\n' "$PROGRAM_DIR" "$CONFIG_PATH"
  printf '   with HOME=%s, Restart=on-failure, NoNewPrivileges, ProtectSystem=strict,\n' "$SERVICE_HOME"
  printf '   write access to its home, data, files and secrets folders below %s and nowhere else,\n' "$STATE_ROOT"
  printf '   at most 75%% of the memory, 2048 tasks and 65536 open files, no core dumps, no way to\n'
  printf '   link-local (cloud metadata) addresses, ProtectHome, PrivateDevices, ProtectProc,\n'
  printf '   RestrictNamespaces,\n'
  printf '   RestrictAddressFamilies, SystemCallFilter=@system-service and CAP_NET_BIND_SERVICE\n'
  printf '   only for a low HTTP port or ACME; the unit is refreshed on update.\n'
  printf "   Would ask for the password of Strata's administrator (hidden) and have Strata set it\n"
  printf '   before the first start; at the end it says how to log in.\n'
  printf '   No firewall rule would be made unless --allow-firewall-from names who may reach\n'
  printf '   Strata; the installer would say which port is reachable from where.\n'
  printf '\n6. Update:\n'
  printf '   On an existing installation, would offer changed answers, take a pg_dump -Fc\n'
  printf '   backup into the root-only %s folder and print its path, stop the unit and\n' "$BACKUP_DIR"
  printf '   switch it off, replace the program and configuration, refresh the unit, optionally\n'
  printf '   run the upgrade as %s, then start the unit when it was running before, or when you\n' "$SERVICE_USER"
  printf '   say so. A first run on a database that already holds data takes the backup too.\n'
  printf '   If the new version fails after a migration may have run, the old version is not\n'
  printf '   started over the database; the administrator is told where the backup is.\n'
}

show_dry_run() {
  local old_os
  old_os=$(uname -s 2>/dev/null || printf unknown)
  printf 'Strata installer for Linux - DRY RUN (nothing is asked and nothing is changed)\n'
  if [[ $old_os != Linux ]]; then
    printf 'Note: this host is %s; the real installer supports Debian/Ubuntu Linux only.\n' "$old_os"
  fi
  find_existing_installation
  case "$RUN_KIND" in
    update) printf 'Existing installation: found; this run would offer update answers.\n' ;;
    again) printf 'Existing installation: an earlier run did not finish; this one would ask first-install questions and use what that one made.\n' ;;
    first) printf 'Existing installation: not found; this run would ask first-install questions.\n' ;;
  esac
  if (( EUID != 0 )); then printf 'Note: without root this can only see what everybody may.\n'; fi
  show_dry_run_databases
  show_dry_run_program
  show_dry_run_service
  printf '\nDry run finished. No files, users, units, packages or downloads were changed.\n'
}

read_database_selection() {
  local default_name=$1 default_many=$2 default_list=$3 default_filter=${4:-}
  if [[ -z $default_filter ]]; then default_filter='%d'; fi
  ask_yes_no 'Serve many databases with dbfilter instead of one db_name?' "$default_many"
  if (( ANSWER )); then
    ask_text 'dbfilter (%d is database name from host)' "$default_filter" 0 0 0
    DB_FILTER=$REPLY_VALUE
    if [[ -z $DB_FILTER || ${#DB_FILTER} -gt 256 ]]; then die 'dbfilter must be one nonempty line of at most 256 characters.'; fi
    DB_NAME=''
    ask_yes_no 'Keep the database manager (list_db)?' "$default_list"
    LIST_DB=$ANSWER
  else
    ask_text 'Database name (db_name)' "$default_name" 0 0 0
    DB_NAME=$REPLY_VALUE
    validate_answered_name "$DB_NAME" db_name 'db_name'
    DB_FILTER=''
    ask_yes_no 'Enable the database manager (list_db)?' "$default_list"
    LIST_DB=$ANSWER
  fi
}

read_database_answers() {
  # with-provisioning use-plan-connection
  local with_provisioning=${1:-0} use_plan_connection=${2:-0}
  local default_host default_port port_text parsed_port default_user default_ssl
  local default_filter default_many default_name default_list current_password minimum
  default_host=$(existing_value db_host localhost)
  default_port=5432
  port_text=$(existing_value db_port 5432)
  if [[ $port_text =~ ^[0-9]+$ ]] && (( 10#$port_text >= 1 && 10#$port_text <= 65535 )); then
    default_port=$((10#$port_text))
  fi
  default_user=$(existing_value db_user strata)
  default_filter=$(existing_value dbfilter '')
  default_many=0
  if [[ -n $default_filter ]]; then default_many=1; fi
  default_name=$(existing_value db_name strata)
  if [[ -z $default_name ]]; then default_name=strata; fi
  existing_bool list_db 1
  default_list=$ANSWER

  if (( use_plan_connection )); then
    DB_HOST=${DB_HOST:-localhost}
    DB_PORT=${DB_PORT:-5432}
  else
    ask_text 'PostgreSQL host' "$default_host" 0 0 0
    DB_HOST=$REPLY_VALUE
    ask_whole_number 'PostgreSQL port' "$default_port" 1 65535
    DB_PORT=$REPLY_VALUE
  fi
  ask_text 'PostgreSQL user for Strata' "$default_user" 0 0 0
  DB_USER=$REPLY_VALUE
  validate_answered_name "$DB_USER" db_user 'The Strata PostgreSQL user'
  default_ssl=$(default_sslmode_for_host "$DB_HOST" "$(existing_value db_sslmode '')" "$default_host")
  current_password=$(existing_value db_password '')
  minimum=1
  if (( with_provisioning )); then minimum=12; fi
  ask_secret_value 'PostgreSQL password for Strata' "$current_password" "$minimum" 0 1
  DB_PASSWORD=$REPLY_VALUE
  ask_choice 'PostgreSQL SSL mode' 'disable allow prefer require verify-ca verify-full' "$default_ssl"
  DB_SSLMODE=$REPLY_VALUE
  read_database_selection "$default_name" "$default_many" "$default_list" "$default_filter"
  DB_ANSWERED=1
}

read_postgres_step() {
  local default_name default_filter
  ask_yes_no 'Install a new local PostgreSQL server from Debian/Ubuntu packages?' 0
  PG_INSTALL=$ANSWER
  if (( PG_INSTALL )); then
    printf 'The distributed PostgreSQL package listens on localhost:5432 by default.\n'
    DB_HOST=localhost
    DB_PORT=5432
    PG_ADMIN_USER=postgres
    PG_ADMIN_PASSWORD=''
    DB_USER=$(existing_value db_user strata)
    ask_text 'PostgreSQL user for Strata' "$DB_USER" 0 0 0
    DB_USER=$REPLY_VALUE
    validate_answered_name "$DB_USER" db_user 'The Strata PostgreSQL user'
    ask_secret_value 'PostgreSQL password for Strata' "$(existing_value db_password '')" 12 0 1
    DB_PASSWORD=$REPLY_VALUE
    local default_ssl
    default_ssl=$(default_sslmode_for_host localhost "$(existing_value db_sslmode '')" "$(existing_value db_host 'localhost')")
    ask_choice 'PostgreSQL SSL mode' 'disable allow prefer require verify-ca verify-full' "$default_ssl"
    DB_SSLMODE=$REPLY_VALUE
    default_name=$(existing_value db_name strata)
    if [[ -z $default_name ]]; then default_name=strata; fi
    default_filter=$(existing_value dbfilter '')
    local default_many=0 default_list=1
    if [[ -n $default_filter ]]; then default_many=1; fi
    existing_bool list_db 1
    default_list=$ANSWER
    read_database_selection "$default_name" "$default_many" "$default_list" "$default_filter"
    DB_ANSWERED=1
    DO_POSTGRES=1
    return 0
  fi

  local default_host default_port_text default_port
  default_host=$(existing_value db_host localhost)
  default_port_text=$(existing_value db_port 5432)
  default_port=5432
  if [[ $default_port_text =~ ^[0-9]+$ ]] && (( 10#$default_port_text >= 1 && 10#$default_port_text <= 65535 )); then
    default_port=$((10#$default_port_text))
  fi
  ask_text 'Existing PostgreSQL host' "$default_host" 0 0 0
  DB_HOST=$REPLY_VALUE
  ask_whole_number 'Existing PostgreSQL port' "$default_port" 1 65535
  DB_PORT=$REPLY_VALUE
  ask_text 'PostgreSQL administrator user' 'postgres' 0 0 0
  PG_ADMIN_USER=$REPLY_VALUE
  ask_new_secret 'PostgreSQL administrator password (hidden)' 1 1
  PG_ADMIN_PASSWORD=$REPLY_VALUE
  read_database_answers 1 1
}

# Whether this run makes the PostgreSQL user the database manager brings backups back as: there is a manager, and the settings
# name no such user yet. One they name stays as it is.
restore_user_is_due() {
  local filter=$DB_FILTER
  if [[ -n $(existing_value db_restore_user '') ]]; then return 1; fi
  if (( DB_ANSWERED )); then
    ANSWER=$LIST_DB
  else
    filter=$(existing_value dbfilter '')
    existing_bool list_db 1
  fi
  [[ -n $filter ]] && (( ANSWER ))
}

# Asks for that user where it is missing. Step 1 has the administrator of PostgreSQL already; without it one is needed: on this
# computer the account postgres, as which root needs no password, else a name and a password.
read_restore_user_step() {
  if ! restore_user_is_due; then return 0; fi
  if (( ! DO_POSTGRES )); then
    printf 'The database manager brings a backup back as a PostgreSQL user of its own, which the settings do not name yet.\n'
    ask_yes_no 'Make that user now (needs the administrator of PostgreSQL)?' 1
    if (( ! ANSWER )); then
      warn 'Without db_restore_user the database manager brings no backup back.'
      return 0
    fi
    if (( ! DB_ANSWERED )); then
      DB_HOST=$(existing_value db_host localhost)
      DB_PORT=$(existing_value db_port 5432)
      DB_USER=$(existing_value db_user strata)
      DB_PASSWORD=$(existing_value db_password '')
      DB_SSLMODE=$(default_sslmode_for_host "$DB_HOST" "$(existing_value db_sslmode '')" "$DB_HOST")
      validate_plain_database_name "$DB_USER" 'The Strata PostgreSQL user'
    fi
    PSQL_BIN=$(command -v psql || true)
    if [[ -n $PSQL_BIN ]] && is_loopback_address "$DB_HOST" && run_psql_peer 'SELECT 1;' && [[ $(trim "$PSQL_OUT") == 1 ]]; then
      PG_PEER=1
    else
      ask_text 'PostgreSQL administrator user' 'postgres' 0 0 0
      PG_ADMIN_USER=$REPLY_VALUE
      ask_new_secret 'PostgreSQL administrator password (hidden)' 1 1
      PG_ADMIN_PASSWORD=$REPLY_VALUE
    fi
  fi
  MAKE_RESTORE_USER=1
  CONFIG_DIRTY=1
}

# What stands here of Redis: none, ours (set up by this installer) or another's, which other programs may use.
redis_owner() {
  if [[ -f $REDIS_ACL_FILE && ! -L $REDIS_ACL_FILE ]]; then
    printf 'ours'
  elif [[ -e $REDIS_CONFIG || -L $REDIS_CONFIG ]] || command -v redis-server >/dev/null 2>&1; then
    printf 'others'
  else
    printf 'none'
  fi
}

# Tells how to give Strata a user in a Redis this installer does not touch.
show_redis_user_rule() {
  printf 'Give Strata a Redis user of its own that can do nothing but this (Redis 6.2 or newer), not the default user:\n'
  printf '  ACL SETUSER strata on >PASSWORD resetkeys resetchannels &strata:* -@all +auth +hello +ping +select +publish +subscribe +unsubscribe\n'
}

# Decides REDIS_INSTALL after a yes to installing. A Redis that is here already is not set up anew: that would lock out every
# other program that logs in to it, and one of ours whose password the settings hold works as it is.
plan_redis_install() {
  REDIS_INSTALL=0
  case "$(redis_owner)" in
    none) REDIS_INSTALL=1 ;;
    ours)
      if [[ $(existing_value redis_user '') == strata && -n $(existing_value redis_password '') ]]; then
        printf 'The Redis this installer set up is here already and stays as it is.\n'
      else
        REDIS_INSTALL=1 # an earlier run failed before the settings were written, so nobody has the password
      fi
      ;;
    others)
      warn "Redis is already on this computer and other programs may use it, so this installer does not change it. To share it, answer yes to the next question and give its address."
      show_redis_user_rule
      ;;
  esac
}

# Asks for the settings with which the servers share a Redis.
read_shared_redis() {
  local current_user current_password
  current_user=$(existing_value redis_user '')
  current_password=$(existing_value redis_password '')
  ask_text 'Redis address (redis:// only to this computer; rediss:// to another; database 0 to 15)' "$(existing_value redis_url '')" 0 0 0
  REDIS_URL=$REPLY_VALUE
  validate_redis_url "$REDIS_URL"
  ask_text 'Redis ACL user name (may be blank)' "$current_user" 1 1 0
  REDIS_USER=$REPLY_VALUE
  ask_secret_value 'Redis password (hidden)' "$current_password" 1 1
  REDIS_PASSWORD=$REPLY_VALUE
  ask_text 'Redis CA certificate PEM file (full path; blank uses the system CAs)' "$(existing_value redis_ca_file '')" 1 1 1
  REDIS_CA_FILE=$REPLY_VALUE
  if [[ -n $REDIS_CA_FILE && ! -f $REDIS_CA_FILE ]]; then die "Redis CA file not found: $REDIS_CA_FILE"; fi
}

read_redis_step() {
  local default_share=0
  printf '\nRedis is optional. Several Strata servers of one installation can share one Redis for changes and shared counts.\n'
  ask_yes_no 'Install redis-server from Debian/Ubuntu packages?' 0
  REDIS_INSTALL=$ANSWER
  if (( REDIS_INSTALL )); then plan_redis_install; fi
  if (( REDIS_INSTALL )) || [[ -n $(existing_value redis_url '') ]]; then default_share=1; fi
  ask_yes_no 'Do the servers share a Redis?' "$default_share"
  if (( ! ANSWER )); then
    if (( REDIS_INSTALL )); then
      warn 'A Redis installed here is configured for Strata with a generated ACL password; not installing it because sharing was answered No.'
      REDIS_INSTALL=0
    fi
    REDIS_URL=''
    REDIS_USER=''
    REDIS_PASSWORD=''
    REDIS_CA_FILE=''
  elif (( REDIS_INSTALL )); then
    printf 'Redis installed here will listen on 127.0.0.1:6379 for Strata with the ACL user strata and a generated password.\n'
    REDIS_URL='redis://127.0.0.1:6379/0'
    REDIS_USER='strata'
    make_random_password
    REDIS_PASSWORD=$REPLY_VALUE
    REDIS_CA_FILE=''
  else
    read_shared_redis
  fi
}

state_path_nosymlink_normalized() {
  local path=$1 current='' part
  if [[ $path != /* ]]; then return 1; fi
  case "$path" in
    *//*|*/|*$'\n'*|*[[:cntrl:]]*) return 1 ;;
  esac
  local -a parts
  IFS=/ read -r -a parts <<< "${path#/}"
  for part in "${parts[@]}"; do
    if [[ -z $part || $part == . || $part == .. ]]; then return 1; fi
    current="$current/$part"
    if [[ -L $current ]]; then return 2; fi
  done
  return 0
}

validate_safe_state_folder() {
  # review: state folders must sit below the root-owned state root; every parent is root-owned and not writable by the service.
  local path=$1 what=$2 owner gid mode current service_uid service_gid last i LC_ALL=C
  local -a parts
  if [[ -z $path ]]; then return 0; fi
  local rc=0
  state_path_nosymlink_normalized "$path" || rc=$?
  if (( rc == 2 )); then die "$what cannot contain a symbolic link: $path"; fi
  if (( rc != 0 )); then die "$what must be a normalized full path without . or ..: $path"; fi
  if [[ $path != "$STATE_ROOT/"* ]]; then
    die "$what must be a dedicated folder inside $STATE_ROOT in this first version."
  fi
  # These names stand in the systemd unit, where a space, a quote or a % would give the service other folders to write in.
  if [[ ! $path =~ ^[A-Za-z0-9._/-]+$ ]]; then
    die "$what may hold only letters, digits, dots, hyphens and underscores: $path"
  fi
  if [[ -L $STATE_ROOT ]]; then die "The state folder cannot be a symbolic link: $STATE_ROOT"; fi
  if [[ -e $STATE_ROOT ]]; then
    if [[ ! -d $STATE_ROOT ]]; then die "The state folder is not a directory: $STATE_ROOT"; fi
    read -r owner gid mode < <(stat -c '%u %g %a' -- "$STATE_ROOT")
    if [[ $owner != 0 ]] || (( (8#$mode & 0022) != 0 )); then
      die "The state folder $STATE_ROOT must be owned by root and not writable by group or other."
    fi
  fi
  local rel=${path#"$STATE_ROOT"/}
  local -a parts
  IFS=/ read -r -a parts <<< "$rel"
  current=$STATE_ROOT
  last=$((${#parts[@]} - 1))
  for ((i = 0; i < last; i++)); do
    current="$current/${parts[i]}"
    if [[ -L $current ]]; then die "$what cannot contain a symbolic link: $current"; fi
    if [[ -e $current ]]; then
      if [[ ! -d $current ]]; then die "$what parent is not a folder: $current"; fi
      read -r owner gid mode < <(stat -c '%u %g %a' -- "$current")
      if [[ $owner != 0 ]] || (( (8#$mode & 0022) != 0 )); then
        die "$what parent folder must be owned by root and not writable by group or other: $current"
      fi
    fi
  done
  if [[ -L $path ]]; then die "$what cannot be a symbolic link: $path"; fi
  if [[ -e $path ]]; then
    if [[ ! -d $path ]]; then die "$what must be a folder: $path"; fi
    read -r owner gid mode < <(stat -c '%u %g %a' -- "$path")
    service_uid=$(getent passwd "$SERVICE_USER" 2>/dev/null | cut -d: -f3 || true)
    service_gid=$(getent group "$SERVICE_GROUP" 2>/dev/null | cut -d: -f3 || true)
    if [[ $owner != 0 && ( -z $service_uid || $owner != "$service_uid" ) ]]; then
      die "$what must be owned by root or $SERVICE_USER: $path"
    fi
    if [[ $gid != 0 && ( -z $service_gid || $gid != "$service_gid" ) ]]; then
      die "$what group must be root or $SERVICE_GROUP: $path"
    fi
    if (( (8#$mode & 0002) != 0 )); then die "$what must not be world-writable: $path"; fi
  fi
}

path_contains() {
  [[ $1 == "$2" || $1 == "$2/"* ]]
}

validate_distinct_state_folders() {
  local data_full=${NEWCFG[data_dir]} files_full=${NEWCFG[files_dir]-} secrets_full=${NEWCFG[secrets_dir]}
  if path_contains "$secrets_full" "$data_full" || path_contains "$data_full" "$secrets_full"; then
    die 'secrets_dir must be separate from data_dir and neither may contain the other.'
  fi
  if [[ -n $files_full ]] && { path_contains "$secrets_full" "$files_full" || path_contains "$files_full" "$secrets_full"; }; then
    die 'secrets_dir must be separate from files_dir and neither may contain the other.'
  fi
}

validate_admin_only_program_folder() {
  local path=$1 what=$2 owner group mode current segment rc
  if [[ -z $path ]]; then die "$what is needed."; fi
  if [[ $path != "$PROGRAM_DIR/"* ]]; then
    die "$what must be a folder inside $PROGRAM_DIR so no user can change what Strata loads or serves: $path"
  fi
  rc=0
  state_path_nosymlink_normalized "$path" || rc=$?
  if (( rc == 2 )); then die "$what cannot contain a symbolic link: $path"; fi
  if (( rc != 0 )); then die "$what must be a normalized full path without . or ..: $path"; fi
  local -a parts
  IFS=/ read -r -a parts <<< "${path#/}"
  current=''
  for segment in "${parts[@]}"; do
    current="$current/$segment"
    if [[ -L $current ]]; then die "$what cannot contain a symbolic link: $current"; fi
    if [[ -e $current ]]; then
      if [[ ! -d $current ]]; then die "$what path is not a folder: $current"; fi
      read -r owner group mode < <(stat -c '%u %g %a' -- "$current")
      if [[ $owner != 0 ]] || (( (8#$mode & 0022) != 0 )); then
        die "$what must be in a root-owned folder not writable by group or other: $current"
      fi
    fi
  done
}

# Copies the answered database and shared-Redis values into the configuration being built.
record_connection_answers() {
  if (( DB_ANSWERED )); then
    NEWCFG[db_host]=$DB_HOST
    NEWCFG[db_port]=$DB_PORT
    NEWCFG[db_user]=$DB_USER
    NEWCFG[db_password]=$DB_PASSWORD
    NEWCFG[db_sslmode]=$DB_SSLMODE
    NEWCFG[db_name]=$DB_NAME
    NEWCFG[dbfilter]=$DB_FILTER
    if (( LIST_DB )); then NEWCFG[list_db]=True; else NEWCFG[list_db]=False; fi
  fi
  if [[ -n $RESTORE_USER ]]; then
    NEWCFG[db_restore_user]=$RESTORE_USER
    NEWCFG[db_restore_password]=$RESTORE_PASSWORD
  fi
  if (( DO_REDIS )); then
    NEWCFG[redis_url]=$REDIS_URL
    NEWCFG[redis_user]=$REDIS_USER
    NEWCFG[redis_password]=$REDIS_PASSWORD
    NEWCFG[redis_ca_file]=$REDIS_CA_FILE
  fi
}

# Whether the settings have no limit on the memory of a request, which installers before 2026-12-23 wrote by themselves.
memory_is_unlimited() {
  [[ $(existing_value limit_memory_mb '') =~ ^0+$ ]]
}

# Refuses a certificate file that is missing or lies where the service sees nothing: its unit closes the homes to it and
# gives it a /tmp of its own.
assert_certificate_place() {
  local file=$1 what=$2 real
  if [[ ! -f $file ]]; then die "$what was not found: $file"; fi
  real=$(readlink -f -- "$file") || die "$what cannot be looked at: $file"
  case "$real/" in
    /home/*|/root/*|/run/user/*|/tmp/*|/var/tmp/*)
      die "$what lies in $real, a place that is closed to the service. Put it below $CONFIG_DIR, for example."
      ;;
  esac
}

# Refuses a private key every account of the computer may read.
assert_key_not_shared() {
  local mode
  mode=$(stat -L -c '%a' -- "$1") || die "The private key cannot be looked at: $1"
  if (( (8#$mode & 0007) != 0 )); then
    die "Every account of this computer may read the private key $1. Take that away first: chmod o= $1"
  fi
}

# The certificate, its key and the certificates of Redis' authority as the settings of this run name them, one on each line.
planned_certificates() {
  local key file
  for key in certificate certificate_key redis_ca_file; do
    file=$(effective_setting "$key" '')
    if [[ -n $file ]]; then printf '%s\n' "$file"; fi
  done
}

# Refuses, before anything is switched, a certificate file the service's account cannot read.
assert_certificates_readable() {
  local file
  while IFS= read -r file; do
    if ! runuser -u "$SERVICE_USER" -- test -r "$file"; then
      die "The service's account $SERVICE_USER cannot read $file, so Strata could not start with it. Let its group read it: chgrp $SERVICE_GROUP $file; chmod 0640 $file. Every folder above it must let the account pass (chmod o+x, or its group $SERVICE_GROUP). Then run this again."
    fi
  done < <(planned_certificates)
}

# Where the files people add lie: files_dir, or data_dir/filestore/<database> while that is blank.
files_folder() {
  local data_dir=$1 files_dir=$2 database=$3
  printf '%s' "${files_dir:-$data_dir/filestore/$database}"
}

# Refuses to leave a folder behind that still holds something: Strata would then start without its files, or make new keys
# and no longer read what the old ones sealed.
assert_folder_not_left() {
  local what=$1 before=${2%/} now=${3%/} found
  if [[ $before == "$now" || ! -d $before ]]; then return 0; fi
  found=$(find "$before" -mindepth 1 -print -quit) || die "Could not look through $before."
  if [[ -n $found ]]; then
    die "$what is $before until now and is not empty, and this installer moves no data. Keep that folder; or stop Strata, move what is in it to $now yourself, and run this again."
  fi
}

# Asks for the data, files and secrets folders, each with the present one as its default, into NEWCFG.
read_folder_answers() {
  local data_before files_before secrets_before key
  data_before=$(existing_value data_dir '')
  data_before=${data_before:-$STATE_ROOT/data}
  files_before=$(existing_value files_dir '')
  secrets_before=$(existing_value secrets_dir '')
  secrets_before=${secrets_before:-$STATE_ROOT/secrets}
  ask_text 'Data folder' "$data_before" 0 0 1
  NEWCFG[data_dir]=$REPLY_VALUE
  NEWCFG[files_dir]=''
  if [[ -n $DB_FILTER ]]; then
    printf 'files_dir is left blank because Strata forbids it with dbfilter.\n'
  else
    ask_text 'Files folder (blank, or - when one is shown: inside the data folder, in filestore)' "$files_before" 1 1 1
    NEWCFG[files_dir]=$REPLY_VALUE
  fi
  ask_text 'Secrets key folder (secrets_dir)' "$secrets_before" 0 0 1
  NEWCFG[secrets_dir]=$REPLY_VALUE
  for key in data_dir files_dir secrets_dir; do validate_safe_state_folder "${NEWCFG[$key]}" "$key"; done
  validate_distinct_state_folders
  if (( ! EXISTING_CONFIG )); then return 0; fi
  assert_folder_not_left 'The secrets folder (secrets_dir)' "$secrets_before" "${NEWCFG[secrets_dir]}"
  assert_folder_not_left 'The data folder (data_dir)' "$data_before" "${NEWCFG[data_dir]}"
  key=$(existing_value db_name '') # a database of another name has files of its own
  assert_folder_not_left 'The files folder (files_dir)' "$(files_folder "$data_before" "$files_before" "$key")" "$(files_folder "${NEWCFG[data_dir]}" "${NEWCFG[files_dir]}" "$key")"
}

# Asks where Strata listens and on which port.
read_listening_answers() {
  local default_http_port port_text
  ask_text 'HTTP listen interface (127.0.0.1 only local; 0.0.0.0 all interfaces)' "$(existing_value http_interface 127.0.0.1)" 0 0 0
  NEWCFG[http_interface]=$REPLY_VALUE
  if [[ ${NEWCFG[http_interface]} =~ [[:space:]] ]]; then die 'http_interface must not contain spaces.'; fi
  port_text=$(existing_value http_port 8700)
  default_http_port=8700
  if [[ $port_text =~ ^[0-9]+$ ]] && (( 10#$port_text >= 1 && 10#$port_text <= 65535 )); then default_http_port=$((10#$port_text)); fi
  ask_whole_number 'HTTP port' "$default_http_port" 1 65535
  NEWCFG[http_port]=$REPLY_VALUE
}

# Asks for a certificate somebody else gave, as two files the service will read.
read_certificate_answers() {
  ask_text 'Certificate PEM file (full path)' "$(existing_value certificate '')" 0 0 1
  NEWCFG[certificate]=$REPLY_VALUE
  ask_text 'Certificate private key PEM file (full path)' "$(existing_value certificate_key '')" 0 0 1
  NEWCFG[certificate_key]=$REPLY_VALUE
  assert_certificate_place "${NEWCFG[certificate]}" 'The certificate'
  assert_certificate_place "${NEWCFG[certificate_key]}" "The certificate's private key"
  assert_key_not_shared "${NEWCFG[certificate_key]}"
}

# Asks for what is needed to get a certificate from an authority by itself (ACME).
read_acme_answers() {
  if [[ -n $DB_FILTER ]]; then die 'ACME asks for one database; dbfilter cannot be combined with it.'; fi
  if is_loopback_address "${NEWCFG[http_interface]}"; then die 'ACME needs a non-loopback http_interface so the certificate authority can reach the challenge port.'; fi
  ask_text 'ACME directory HTTPS URL' "$(existing_value acme_directory 'https://acme-v02.api.letsencrypt.org/directory')" 0 0 0
  NEWCFG[acme_directory]=$REPLY_VALUE
  if [[ ${NEWCFG[acme_directory]} != https://* ]]; then die 'acme_directory must be an https:// URL.'; fi
  ask_text 'ACME names, comma-separated' "$(existing_value acme_names '')" 0 0 0
  NEWCFG[acme_names]=$REPLY_VALUE
  if [[ -z ${NEWCFG[acme_names]} ]]; then die 'acme_names is required for ACME.'; fi
  ask_text 'ACME contact email (may be blank)' "$(existing_value acme_email '')" 1 0 0
  NEWCFG[acme_email]=$REPLY_VALUE
  ask_text 'ACME terms URL you have read and agree to' "$(existing_value acme_agree_terms '')" 0 0 0
  NEWCFG[acme_agree_terms]=$REPLY_VALUE
  if [[ ${NEWCFG[acme_agree_terms]} != https://* ]]; then die 'acme_agree_terms must be the https:// URL of terms you have read.'; fi
}

# Asks how connections are encrypted; what does not belong to the answer is left blank.
read_https_answers() {
  local current_tls default_tls tls_mode env_tls key nonlocal=0
  if ! is_loopback_address "${NEWCFG[http_interface]}"; then nonlocal=1; fi
  current_tls=none
  if [[ -n $(existing_value acme_directory '') ]]; then
    current_tls=acme
  elif [[ -n $(existing_value certificate '') ]]; then
    current_tls=certificate
  else
    env_tls=$(existing_value https False)
    case "${env_tls,,}" in true|yes|on|1) current_tls=own ;; esac
  fi
  default_tls=$current_tls
  if (( nonlocal )) && [[ $default_tls == none ]]; then default_tls=own; fi
  ask_choice 'HTTPS mode (none=plain HTTP on loopback, own=Strata certificate, certificate=provided pair, acme=ACME)' 'none own certificate acme' "$default_tls"
  tls_mode=$REPLY_VALUE
  if (( nonlocal )) && [[ $tls_mode == none ]]; then
    warn 'Strata encrypts non-loopback listeners even when https is false; choose own, certificate or acme.'
    ask_choice 'HTTPS mode' 'own certificate acme' own
    tls_mode=$REPLY_VALUE
  fi
  for key in certificate certificate_key acme_directory acme_names acme_email acme_agree_terms; do NEWCFG[$key]=''; done
  NEWCFG[https]=False
  if [[ $tls_mode != none ]]; then NEWCFG[https]=True; fi
  case "$tls_mode" in
    certificate) read_certificate_answers ;;
    acme) read_acme_answers ;;
  esac
}

# Asks for the folders Strata loads its apps and its web pages from.
read_program_folder_answers() {
  local default_addons default_client client_default
  default_addons="$PROGRAM_DIR/apps"
  ask_text 'Mounted apps folder (addons_path)' "$(existing_value addons_path "$default_addons")" 0 0 1
  NEWCFG[addons_path]=$REPLY_VALUE
  validate_admin_only_program_folder "${NEWCFG[addons_path]}" 'addons_path'
  default_client="$PROGRAM_DIR/client"
  if [[ -n $RELEASE_CLIENT_REL ]]; then default_client="$PROGRAM_DIR/$RELEASE_CLIENT_REL"; fi
  client_default=$(existing_value client_dir "$default_client")
  if (( DO_STRATA )); then client_default=$default_client; fi
  ask_text 'Built web client folder (client_dir)' "$client_default" 0 0 1
  NEWCFG[client_dir]=$REPLY_VALUE
  validate_admin_only_program_folder "${NEWCFG[client_dir]}" 'client_dir'
}

# Asks for the limits, and for where errors and the state of the server are reported.
read_operation_answers() {
  local memory
  ask_whole_number 'limit_time_real (seconds per request database statement; 0 = no limit)' "$(existing_value limit_time_real 120)" 0 86400
  NEWCFG[limit_time_real]=$REPLY_VALUE
  if memory_is_unlimited; then memory=''; else memory=$(existing_value limit_memory_mb ''); fi
  ask_whole_number 'limit_memory_mb (blank or - = what suits this computer; 0 = no limit, which is not safe)' "$memory" 0 1048576 1
  NEWCFG[limit_memory_mb]=$REPLY_VALUE
  ask_whole_number 'max_cron_threads (0 = none)' "$(existing_value max_cron_threads 2)" 0 64
  NEWCFG[max_cron_threads]=$REPLY_VALUE

  ask_secret_value 'Sentry DSN (hidden; optional)' "$(existing_value sentry_dsn '')" 0 1
  NEWCFG[sentry_dsn]=$REPLY_VALUE
  ask_text 'Monitor hub URL (blank disables)' "$(existing_value monitor_url '')" 1 1 0
  NEWCFG[monitor_url]=$REPLY_VALUE
  NEWCFG[monitor_key]=''
  NEWCFG[monitor_name]=''
  if [[ -n ${NEWCFG[monitor_url]} ]]; then
    if [[ ${NEWCFG[monitor_url]} =~ [[:space:]] ]]; then die 'monitor_url must not contain spaces.'; fi
    ask_secret_value 'Monitor hub report key (hidden)' "$(existing_value monitor_key '')" 32 0
    NEWCFG[monitor_key]=$REPLY_VALUE
    if ! is_printable_ascii "$REPLY_VALUE" || (( ${#REPLY_VALUE} < 32 || ${#REPLY_VALUE} > 512 )); then die 'monitor_key must be 32 to 512 printable ASCII characters without spaces.'; fi
    ask_text 'Monitor server name (optional)' "$(existing_value monitor_name '')" 1 0 0
    NEWCFG[monitor_name]=$REPLY_VALUE
    if [[ -n ${NEWCFG[monitor_name]} && ! ${NEWCFG[monitor_name]} =~ ^[A-Za-z0-9._-]{1,64}$ ]]; then
      die 'monitor_name must be 1 to 64 letters, digits, dots, underscores or hyphens.'
    fi
  fi
}

# Asks whether there is to be a new master password, and for it.
read_master_password_answer() {
  CHANGE_ADMIN=1
  if [[ -n $EXISTING_ADMIN_HASH ]]; then
    ask_yes_no 'Change the master password (admin_passwd)?' 0
    if (( ! ANSWER )); then CHANGE_ADMIN=0; fi
  fi
  if (( CHANGE_ADMIN )); then
    ask_new_secret 'New master password for the database manager (hidden, at least 12 characters)' 12 1
    NEW_ADMIN_PASSWORD=$REPLY_VALUE
  fi
}

# Whether step 1 went from one database to many or back. The settings of the one do not fit the other: the server refuses a
# files folder or ACME together with dbfilter.
database_count_changed() {
  local before='' now=''
  if (( ! EXISTING_CONFIG || ! DB_ANSWERED )); then return 1; fi
  if [[ -n $(existing_value dbfilter '') ]]; then before=many; fi
  if [[ -n $DB_FILTER ]]; then now=many; fi
  [[ $before != "$now" ]]
}

# Step 4: asks whether to go through the settings, or does so where the answers before need it.
read_configuration_choice() {
  if memory_is_unlimited; then
    warn "limit_memory_mb is 0 in the settings: one request for very many records can take all of this computer's memory. Go through the settings (step 4) and leave it blank; Strata then sets the limit that suits this computer."
  fi
  if database_count_changed; then
    printf 'Step 1 changed between one database and many, so the settings have to be gone through.\n'
    DO_CONFIG=1
  else
    ask_yes_no 'Review or change configuration answers now?' "$((! UPDATE))"
    DO_CONFIG=$ANSWER
  fi
  if (( DO_CONFIG )); then
    read_configuration_step
    CONFIG_DIRTY=1
  elif (( DO_POSTGRES || DO_REDIS )); then
    if (( ! EXISTING_CONFIG )); then die 'A configuration is needed before these answers can be written. Rerun and choose to review configuration answers.'; fi
    CONFIG_DIRTY=1
  fi
}

read_configuration_step() {
  if (( ! DB_ANSWERED )); then
    read_database_answers 0 0
    if (( ! EXISTING_CONFIG )); then
      warn 'No PostgreSQL role or database will be created by this run because step 1 was skipped.'
    fi
  fi
  read_listening_answers
  read_https_answers
  read_folder_answers
  read_program_folder_answers
  read_operation_answers
  record_connection_answers
  if (( ! DO_REDIS )); then
    NEWCFG[redis_url]=$(existing_value redis_url '')
    NEWCFG[redis_user]=$(existing_value redis_user '')
    NEWCFG[redis_password]=$(existing_value redis_password '')
    NEWCFG[redis_ca_file]=$(existing_value redis_ca_file '')
  fi
  CFG_BUILT=1
  read_master_password_answer
}

config_key_managed() {
  [[ -n ${MANAGED_KEYS[$1]+set} ]]
}

# Prints the settings as they are to be: the old text with every setting this installer knows (NEWCFG) in its new value where
# it stood, new ones at the end of [options], and every comment, other section and other setting as it was.
# review: a list may go on in indented lines, which go with their old value; the four of Redis go when none is shared.
updated_config_lines() {
  local line trimmed key='' in_options=0 dropped=0 at insert_at=0 count
  local -a out=()
  local -A seen=()
  while IFS= read -r line || [[ -n $line ]]; do
    trimmed=$(trim "$line")
    if (( dropped )) && [[ -n $trimmed && $line == [[:blank:]]* && $trimmed != \#* && $trimmed != \;* ]]; then continue; fi
    if [[ -n $trimmed && $trimmed != \#* && $trimmed != \;* ]]; then dropped=0; fi
    if is_options_header "${trimmed#$'\xef\xbb\xbf'}"; then
      in_options=$ANSWER
      out+=("$line")
      if (( in_options && insert_at == 0 )); then insert_at=${#out[@]}; fi
      continue
    fi
    if (( in_options )) && [[ $line != [[:blank:]]* && $trimmed != \#* && $trimmed != \;* ]] && read_setting_name "$trimmed" &&
       [[ -n ${NEWCFG[$REPLY_VALUE]+set} || $REPLY_VALUE == redis_* ]] && config_key_managed "$REPLY_VALUE"; then
      key=$REPLY_VALUE
      dropped=1
      if [[ -n ${seen[$key]-} ]] || ! setting_is_written "$key"; then continue; fi
      line="$key = ${NEWCFG[$key]-}"
      seen[$key]=1
      insert_at=$((${#out[@]} + 1))
    fi
    out+=("$line")
  done < <(printf '%s' "$1")
  if (( insert_at == 0 )); then
    out+=('[options]')
    insert_at=${#out[@]}
  fi
  count=${#out[@]}
  for ((at = 0; at < insert_at; at++)); do printf '%s\n' "${out[at]}"; done
  for key in "${CONFIG_KEYS[@]}"; do
    if [[ -z ${seen[$key]-} ]] && setting_is_written "$key"; then printf '%s = %s\n' "$key" "${NEWCFG[$key]-}"; fi
  done
  for ((at = insert_at; at < count; at++)); do printf '%s\n' "${out[at]}"; done
}

# Whether this run gives a setting a line: the four of Redis stand there only while one is shared, and the two of the user
# that backups are brought back as only when there is one.
setting_is_written() {
  case "$1" in
    redis_*) [[ -n ${NEWCFG[redis_url]-} ]] ;;
    db_restore_*) [[ -n ${NEWCFG[$1]-} ]] ;;
    *) [[ -n ${NEWCFG[$1]+set} ]] ;;
  esac
}

# Writes the settings into a file only root may read, from the old text or, when that is empty, from nothing.
build_config_file() {
  local old_text=$1 output=$2
  if [[ -z $old_text ]]; then
    old_text=$'# Strata server settings written by installer/install.sh.\n# Values are read by Strata.\n[options]\n'
  fi
  (umask 077; updated_config_lines "$old_text" > "$output")
}

protect_config_file() {
  local file=$1 group=root mode=0600
  if (( HAS_SERVICE_ACCOUNT )); then group=$SERVICE_GROUP; mode=0640; fi
  if [[ -L $file ]]; then die "Refusing to change access on a symbolic link: $file"; fi
  chown -h root:"$group" -- "$file"
  chmod "$mode" -- "$file"
}

# Keeps the configuration this update replaces as a protected strata.conf.previous copy.
save_previous_configuration() {
  local previous="$CONFIG_PATH.previous" temp
  if [[ -L $previous ]]; then die "Refusing a symbolic-link previous configuration: $previous"; fi
  if [[ -e $previous && ! -f $previous ]]; then die "The previous configuration path is not a regular file: $previous"; fi
  temp="$CONFIG_DIR/strata.conf.previous.$$.$RANDOM"
  PREVIOUS_CONFIG_TEMP=$temp
  (umask 077; printf '%s' "$OLD_CONFIG_TEXT" > "$temp")
  protect_config_file "$temp"
  mv -f -- "$temp" "$previous"
  PREVIOUS_CONFIG_TEMP=''
  protect_config_file "$previous"
  add_change "Kept the previous configuration at $previous"
}

# ------------------------------ planning helpers ------------------------------

# Prints the main changes this run will make before the final confirmation.
show_plan_summary() {
  printf '\nPlanned changes:\n'
  if (( DO_POSTGRES )); then
    if (( PG_INSTALL )); then
      printf '  - PostgreSQL: install distribution packages and provision the role/database answers\n'
    else
      printf '  - PostgreSQL: provision the role/database answers on the existing server\n'
    fi
  else
    printf '  - PostgreSQL: leave as it is\n'
  fi
  if (( MAKE_RESTORE_USER )); then printf '  - PostgreSQL: make a user that backups are brought back as, and write it into the settings\n'; fi
  if (( DO_REDIS )); then
    if (( REDIS_INSTALL )); then
      printf '  - Redis: install redis-server with a generated ACL user and write shared Redis settings\n'
    elif [[ -n $REDIS_URL ]]; then
      printf '  - Redis: write shared Redis settings for %s\n' "$REDIS_URL"
    else
      printf '  - Redis: leave shared Redis settings out of the configuration\n'
    fi
  else
    printf '  - Redis: leave as it is\n'
  fi
  if (( DO_STRATA )); then
    printf '  - Strata program: stage %s and replace %s\n' "$RELEASE_ROOT" "$PROGRAM_DIR"
  else
    printf '  - Strata program: leave as it is\n'
  fi
  if (( CONFIG_DIRTY )); then
    if (( EXISTING_CONFIG )); then
      printf '  - Configuration: write %s and keep the previous copy at %s.previous\n' "$CONFIG_PATH" "$CONFIG_PATH"
    else
      printf '  - Configuration: write %s\n' "$CONFIG_PATH"
    fi
  else
    printf '  - Configuration: leave as it is\n'
  fi
  if (( DO_SERVICE )); then
    if (( ! SERVICE_SHOULD_RUN )); then
      printf '  - Service: refresh %s and leave it stopped\n' "$SERVICE_NAME"
    elif (( EXISTING_SERVICE )); then
      printf '  - Service: stop, refresh and restart %s\n' "$SERVICE_NAME"
    else
      printf '  - Service: install and start %s\n' "$SERVICE_NAME"
    fi
  else
    printf '  - Service: leave as it is\n'
  fi
  if (( UPDATE && EXISTING_CONFIG && (DO_STRATA || DO_SERVICE) )); then
    printf '  - Database: take a pg_dump -Fc backup before switching\n'
  elif (( DO_SERVICE )); then
    printf '  - Database: when it already holds data, take a pg_dump -Fc backup first\n'
  fi
}

show_confirmed_plan() {
  printf '\nThe installer is ready to apply the answers above.\n'
  show_plan_summary
  printf 'It will stop the Strata service during an update and may install the packages you approved.\n'
  ask_yes_no 'Apply these changes now?' 0
  if (( ! ANSWER )); then
    printf 'Cancelled. No changes were made.\n'
    exit 0
  fi
}

# ------------------------------ apply helpers ------------------------------

ensure_service_account() {
  # review: requires a system account with a nologin shell and a system group with no other members; creates only what is missing.
  local group_entry gid members user_entry uid primary shell groups member user_name
  local -a member_list
  if getent group "$SERVICE_GROUP" >/dev/null; then
    group_entry=$(getent group "$SERVICE_GROUP")
    IFS=: read -r _ _ gid members <<< "$group_entry"
    if [[ ! $gid =~ ^[0-9]+$ ]] || (( gid == 0 || gid >= 1000 )); then
      die "Existing group $SERVICE_GROUP is not a non-root system group; refusing to use it."
    fi
    if [[ -n $members ]]; then
      IFS=, read -r -a member_list <<< "$members"
      for member in "${member_list[@]}"; do
        if [[ $member != "$SERVICE_USER" ]]; then
          die "Existing group $SERVICE_GROUP has member $member; refusing to use it. Remove other members or the group."
        fi
      done
    fi
    while IFS=: read -r user_name _ _ primary _; do
      if [[ $primary == "$gid" && $user_name != "$SERVICE_USER" ]]; then
        die "Existing group $SERVICE_GROUP is the primary group of $user_name; refusing to use it."
      fi
    done < <(getent passwd)
  else
    groupadd --system "$SERVICE_GROUP"
    add_change "Created system group $SERVICE_GROUP"
  fi
  if id -u "$SERVICE_USER" >/dev/null 2>&1; then
    user_entry=$(getent passwd "$SERVICE_USER")
    IFS=: read -r _ _ uid primary _ _ shell <<< "$user_entry"
    case "$shell" in
      /usr/sbin/nologin|/sbin/nologin|/bin/false|/usr/bin/false) ;;
      *) die "Existing user $SERVICE_USER has shell $shell, not a nologin shell; refusing to use it." ;;
    esac
    if [[ ! $uid =~ ^[0-9]+$ ]] || (( uid == 0 || uid >= 1000 )); then
      die "Existing user $SERVICE_USER is not a non-root system account; refusing to use it."
    fi
    gid=$(getent group "$SERVICE_GROUP" | cut -d: -f3)
    if [[ $primary != "$gid" ]]; then
      die "Existing user $SERVICE_USER has primary group $primary, not $SERVICE_GROUP; refusing to use it."
    fi
    groups=$(id -Gn "$SERVICE_USER" 2>/dev/null) || die "Could not inspect groups of $SERVICE_USER."
    if [[ $groups != "$SERVICE_GROUP" ]]; then
      die "Existing user $SERVICE_USER belongs to other groups: $groups; refusing to use it."
    fi
  else
    useradd --system --gid "$SERVICE_GROUP" --home-dir "$SERVICE_HOME" --no-create-home --shell /usr/sbin/nologin "$SERVICE_USER"
    SERVICE_ACCOUNT_CREATED=1
    add_change "Created system user $SERVICE_USER (no login shell)"
  fi
  HAS_SERVICE_ACCOUNT=1
}

ensure_plain_directory() {
  local path=$1 owner=$2 group=$3 mode=$4
  if [[ -L $path ]]; then die "Refusing a symbolic link folder: $path"; fi
  if [[ ! -d $path ]]; then
    install -d -m "$mode" -o "$owner" -g "$group" -- "$path"
    add_change "Created folder $path"
  fi
  if [[ -L $path || ! -d $path ]]; then die "Expected a real folder: $path"; fi
  chown -h "$owner:$group" -- "$path"
  chmod "$mode" -- "$path"
}

ensure_state_root_directory() {
  local group=root mode=0700 owner gid current_mode
  if (( HAS_SERVICE_ACCOUNT )); then group=$SERVICE_GROUP; mode=0750; fi
  if [[ -L $STATE_ROOT ]]; then die "Refusing a symbolic link state folder: $STATE_ROOT"; fi
  if [[ -e $STATE_ROOT && ! -d $STATE_ROOT ]]; then die "The state folder is not a directory: $STATE_ROOT"; fi
  if [[ ! -d $STATE_ROOT ]]; then
    install -d -m "$mode" -o root -g "$group" -- "$STATE_ROOT"
    add_change "Created folder $STATE_ROOT"
  fi
  if [[ -L $STATE_ROOT || ! -d $STATE_ROOT ]]; then die "Expected a real folder: $STATE_ROOT"; fi
  read -r owner gid current_mode < <(stat -c '%u %g %a' -- "$STATE_ROOT")
  if [[ $owner != 0 ]]; then die "The state folder must be owned by root: $STATE_ROOT"; fi
  chown -h root:"$group" -- "$STATE_ROOT"
  chmod "$mode" -- "$STATE_ROOT"
  add_change "Ensured $STATE_ROOT is owned by root:$group with mode $mode"
}

ensure_state_parents() {
  local path=$1 what=$2 current=$STATE_ROOT owner gid mode rel segment last i
  local parent_group=root
  if (( HAS_SERVICE_ACCOUNT )); then parent_group=$SERVICE_GROUP; fi
  rel=${path#"$STATE_ROOT"/}
  local -a parts
  IFS=/ read -r -a parts <<< "$rel"
  last=$((${#parts[@]} - 1))
  for ((i = 0; i < last; i++)); do
    current="$current/${parts[i]}"
    if [[ -L $current ]]; then die "$what cannot contain a symbolic link: $current"; fi
    if [[ ! -e $current ]]; then
      install -d -m 0750 -o root -g "$parent_group" -- "$current"
      add_change "Created root-owned parent folder $current"
    fi
    if [[ -L $current || ! -d $current ]]; then die "$what parent must be a real folder: $current"; fi
    read -r owner gid mode < <(stat -c '%u %g %a' -- "$current")
    if [[ $owner != 0 ]] || (( (8#$mode & 0022) != 0 )); then
      die "$what parent folder must be owned by root and not writable by group or other: $current"
    fi
  done
}

ensure_state_directory() {
  local path=$1 owner=$2 group=$3 mode=$4 what=$5
  validate_safe_state_folder "$path" "$what"
  ensure_state_parents "$path" "$what"
  if [[ -L $path ]]; then die "$what cannot be a symbolic link: $path"; fi
  if [[ ! -d $path ]]; then
    install -d -m "$mode" -o "$owner" -g "$group" -- "$path"
    add_change "Created folder $path"
  fi
  if [[ -L $path || ! -d $path ]]; then die "$what must be a real folder: $path"; fi
  chown -h "$owner:$group" -- "$path"
  chmod "$mode" -- "$path"
}

initialize_state_folders() {
  # review: only top state folders are adjusted; stored data, files and keys are never recursively chowned or chmodded.
  local account_owner=root account_group=root data_mode=0700 files_mode=0700 secrets_mode=0700
  if (( HAS_SERVICE_ACCOUNT )); then
    account_owner=$SERVICE_USER
    account_group=$SERVICE_GROUP
    data_mode=0750
    files_mode=0750
    secrets_mode=0700
  fi
  ensure_state_root_directory
  if (( HAS_SERVICE_ACCOUNT )); then
    ensure_state_directory "$SERVICE_HOME" "$SERVICE_USER" "$SERVICE_GROUP" 0700 'the service home folder'
    add_change "Ensured $SERVICE_HOME is owned by $SERVICE_USER:$SERVICE_GROUP with mode 0700"
  fi
  ensure_state_directory "${NEWCFG[data_dir]}" "$account_owner" "$account_group" "$data_mode" 'data_dir'
  add_change "Ensured ${NEWCFG[data_dir]} is owned by $account_owner:$account_group with mode $data_mode"
  if [[ -n ${NEWCFG[files_dir]} && ${NEWCFG[files_dir]} != "${NEWCFG[data_dir]}" ]]; then
    ensure_state_directory "${NEWCFG[files_dir]}" "$account_owner" "$account_group" "$files_mode" 'files_dir'
    add_change "Ensured ${NEWCFG[files_dir]} is owned by $account_owner:$account_group with mode $files_mode"
  fi
  ensure_state_directory "${NEWCFG[secrets_dir]}" "$account_owner" "$account_group" "$secrets_mode" 'secrets_dir'
  add_change "Ensured ${NEWCFG[secrets_dir]} is owned by $account_owner:$account_group with mode $secrets_mode"
  local group=root mode=0700
  if (( HAS_SERVICE_ACCOUNT )); then group=$SERVICE_GROUP; mode=0750; fi
  ensure_plain_directory "$CONFIG_DIR" root "$group" "$mode"
  add_change "Ensured $CONFIG_DIR is owned by root:$group with mode $mode"
}

apt_update_once() {
  if (( ! APT_UPDATED )); then
    DEBIAN_FRONTEND=noninteractive apt-get update
    APT_UPDATED=1
    add_change 'Refreshed apt package lists'
  fi
}

run_psql_peer() {
  local sql=$1 database=${2:-postgres} output status errfile error_text
  errfile=$(mktemp) || die 'Could not create a temporary file for psql errors.'
  PSQL_ERR_FILE=$errfile
  if output=$( cd / && printf '%s\n' "$sql" | (
      export PGSSLMODE="$DB_SSLMODE"
      exec runuser -u postgres -- "$PSQL_BIN" -X -w -q -t -A -v ON_ERROR_STOP=1 -p "$DB_PORT" -d "$database"
    ) 2>"$errfile"); then
    status=0
  else
    status=$?
  fi
  error_text=$(cat "$errfile" 2>/dev/null || true)
  rm -f -- "$errfile"
  PSQL_ERR_FILE=''
  PSQL_OUT=$output
  PSQL_ERR=$error_text
  return "$status"
}

run_psql() {
  local user=$1 password=$2 database=$3 sql=$4 sslmode=${5:-$DB_SSLMODE} host=${6:-$DB_HOST} port=${7:-$DB_PORT} output status errfile error_text
  if [[ -z $sslmode ]]; then die 'A PostgreSQL SSL mode is needed for every psql connection.'; fi
  errfile=$(mktemp) || die 'Could not create a temporary file for psql errors.'
  PSQL_ERR_FILE=$errfile
  if output=$( cd / && printf '%s\n' "$sql" | (
      export PGCONNECT_TIMEOUT=60 PGSSLMODE="$sslmode"
      if [[ -n $password ]]; then export PGPASSWORD="$password"; else unset PGPASSWORD; fi
      exec "$PSQL_BIN" -X -w -q -t -A -v ON_ERROR_STOP=1 --host="$host" --port="$port" --username="$user" --dbname="$database"
    ) 2>"$errfile"); then
    status=0
  else
    status=$?
  fi
  error_text=$(cat "$errfile" 2>/dev/null || true)
  rm -f -- "$errfile"
  PSQL_ERR_FILE=''
  if [[ -n $password ]]; then
    output=${output//"$password"/[redacted]}
    error_text=${error_text//"$password"/[redacted]}
  fi
  PSQL_OUT=$output
  PSQL_ERR=$error_text
  return "$status"
}

redact_text() {
  local text=$1 secret=$2
  if [[ -n $secret ]]; then printf '%s' "${text//"$secret"/[redacted]}"; else printf '%s' "$text"; fi
}

run_postgres_admin() {
  local database=$1 sql=$2
  if (( PG_INSTALL || PG_PEER )); then
    run_psql_peer "$sql" "$database"
  else
    run_psql "$PG_ADMIN_USER" "$PG_ADMIN_PASSWORD" "$database" "$sql" "$DB_SSLMODE"
  fi
}

postgres_admin_error() {
  if (( PG_INSTALL || PG_PEER )); then
    redact_text "$PSQL_ERR" "$DB_PASSWORD"
  else
    redact_text "$(redact_text "$PSQL_ERR" "$DB_PASSWORD")" "$PG_ADMIN_PASSWORD"
  fi
}

# Makes the statement for a new, empty database, as Strata's database manager does (MakeDatabase in
# src/storage/PostgresDatabases.cpp): from PostgreSQL 17 with Unicode's own capitals and small letters, because one set up
# without a language knows only A to Z and a search for one word in capitals misses it in small letters there (ROADMAP 384).
# Takes names that are quoted already.
new_database_sql() {
  local quoted_name=$1 quoted_owner=$2 version=$3 language=''
  if [[ $version =~ ^[0-9]+$ ]] && (( version >= 170000 )); then language=" LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8'"; fi
  printf '%s' "CREATE DATABASE $quoted_name OWNER $quoted_owner ENCODING 'UTF8' TEMPLATE template0$language;"
}

# The first release of each PostgreSQL series without the security holes known in December 2026. A distribution mends its
# packages under the same numbers as PostgreSQL does.
postgres_least_release() {
  case "$1" in
    18) printf 7 ;;
    17) printf 12 ;;
    16) printf 16 ;;
    15) printf 20 ;;
    14) printf 25 ;;
  esac
}

# Says what is wrong with a version of PostgreSQL, as server_version_num gives it (170012), or nothing. A series newer than
# the ones known here passes, one older than all of them does not.
postgres_version_problem() {
  local version=$1 series release least
  if [[ ! $version =~ ^[0-9]{5,6}$ ]]; then printf "PostgreSQL's version '%s' cannot be read." "$version"; return 0; fi
  series=$((10#$version / 10000))
  release=$((10#$version % 10000))
  least=$(postgres_least_release "$series")
  if (( series < 14 )); then
    printf 'PostgreSQL %s gets no security fixes any more.' "$series"
  elif [[ -n $least ]] && (( release < least )); then
    printf 'PostgreSQL %s.%s has known security holes; the least to use is %s.%s.' "$series" "$release" "$series" "$least"
  fi
}

# Installs the distribution's PostgreSQL and waits until it answers.
install_postgres_packages() {
  local attempt=0
  apt_update_once
  DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends postgresql postgresql-client
  add_change 'Installed PostgreSQL and PostgreSQL client packages with apt'
  if command -v systemctl >/dev/null 2>&1; then
    systemctl enable --now postgresql
    add_change 'Enabled and started the distribution postgresql service'
  fi
  while ! pg_isready -q -p "$DB_PORT" >/dev/null 2>&1; do
    attempt=$((attempt + 1))
    if (( attempt >= 30 )); then die 'PostgreSQL did not become ready on its local socket.'; fi
    sleep 1
  done
}

# Makes Strata's own role, which may log in and, where it needs it, make databases, and nothing else.
create_database_role() {
  local quoted_user=$1 need_createdb=$2 verifier verifier_literal sql
  make_scram_verifier "$DB_PASSWORD"
  verifier=$REPLY_VALUE
  quote_sql_literal "$verifier"
  verifier_literal=$REPLY_VALUE
  sql="CREATE ROLE $quoted_user LOGIN"
  if (( need_createdb )); then sql="$sql CREATEDB"; fi
  sql="$sql NOSUPERUSER NOCREATEROLE NOREPLICATION NOBYPASSRLS PASSWORD $verifier_literal;"
  if ! run_postgres_admin postgres "$sql"; then die "Could not create PostgreSQL role $DB_USER: $(postgres_admin_error)"; fi
  if (( need_createdb )); then
    add_change "Created PostgreSQL role $DB_USER (LOGIN CREATEDB NOSUPERUSER NOCREATEROLE NOREPLICATION NOBYPASSRLS)"
  else
    add_change "Created PostgreSQL role $DB_USER (LOGIN NOCREATEDB NOSUPERUSER NOCREATEROLE NOREPLICATION NOBYPASSRLS)"
  fi
}

# Refuses a role that gets more than its own rights through another it is a member of.
assert_role_has_no_privileges() {
  local user_literal=$1 member_sql unsafe
  member_sql="WITH RECURSIVE MemberRoles(roleid) AS (
  SELECT m.roleid FROM pg_auth_members m
  WHERE m.member = (SELECT oid FROM pg_roles WHERE rolname = $user_literal)
  UNION
  SELECT m.roleid FROM pg_auth_members m JOIN MemberRoles x ON m.member = x.roleid
)
SELECT g.rolname FROM pg_roles g JOIN MemberRoles x ON g.oid = x.roleid
WHERE g.rolname LIKE 'pg\_%' OR g.rolsuper OR g.rolcreaterole OR g.rolcreatedb OR g.rolreplication OR g.rolbypassrls
ORDER BY g.rolname;"
  if ! run_postgres_admin postgres "$member_sql"; then die "Could not inspect PostgreSQL role memberships: $(postgres_admin_error)"; fi
  unsafe=$(printf '%s\n' "$PSQL_OUT" | awk 'NF { print }' | paste -sd, -)
  if [[ -n $unsafe ]]; then
    die "PostgreSQL role $DB_USER is a member of privileged or predefined role(s): $unsafe. Left unchanged; remove those memberships or choose another db_user."
  fi
}

# Makes Strata's role, or checks the one that is there and leaves it unchanged.
ensure_database_role() {
  local need_createdb=0 expected_createdb=f quoted_user user_literal role_sql role_line
  local rname rsuper rcreatedb rlogin rcreaterole rreplication rbypassrls
  if [[ -n $DB_FILTER || $LIST_DB == 1 ]]; then need_createdb=1; expected_createdb=t; fi
  quote_identifier "$DB_USER"
  quoted_user=$REPLY_VALUE
  quote_sql_literal "$DB_USER"
  user_literal=$REPLY_VALUE
  role_sql="SELECT rolname, rolsuper, rolcreatedb, rolcanlogin, rolcreaterole, rolreplication, rolbypassrls FROM pg_roles WHERE rolname = $user_literal;"
  if ! run_postgres_admin postgres "$role_sql"; then die "Could not inspect PostgreSQL roles: $(postgres_admin_error)"; fi
  role_line=$(printf '%s\n' "$PSQL_OUT" | awk 'NF { print; exit }')
  if [[ -z $role_line ]]; then
    create_database_role "$quoted_user" "$need_createdb"
  else
    IFS='|' read -r rname rsuper rcreatedb rlogin rcreaterole rreplication rbypassrls <<< "$role_line"
    if [[ $rsuper != f || $rcreatedb != "$expected_createdb" || $rlogin != t || $rcreaterole != f || $rreplication != f || $rbypassrls != f ]]; then
      die "PostgreSQL role $DB_USER already exists but is not LOGIN with the needed CREATEDB setting and without superuser, CREATEROLE, REPLICATION or BYPASSRLS. Left unchanged; fix it manually or choose another db_user."
    fi
    assert_role_has_no_privileges "$user_literal"
  fi
}

# Makes the one database, closed to every other role, or checks that the one there is Strata's.
ensure_strata_database() {
  local version=$1 quoted_db db_literal quoted_user db_sql owner create_db_sql
  quote_identifier "$DB_USER"
  quoted_user=$REPLY_VALUE
  quote_identifier "$DB_NAME"
  quoted_db=$REPLY_VALUE
  quote_sql_literal "$DB_NAME"
  db_literal=$REPLY_VALUE
  db_sql="SELECT pg_get_userbyid(datdba) FROM pg_database WHERE datname = $db_literal;"
  if ! run_postgres_admin postgres "$db_sql"; then die "Could not inspect PostgreSQL databases: $(postgres_admin_error)"; fi
  owner=$(printf '%s\n' "$PSQL_OUT" | awk 'NF { print; exit }')
  if [[ -z $owner ]]; then
    create_db_sql=$(new_database_sql "$quoted_db" "$quoted_user" "$version")
    if ! run_postgres_admin postgres "$create_db_sql"; then die "Could not create PostgreSQL database $DB_NAME: $(postgres_admin_error)"; fi
    if ! run_postgres_admin postgres "REVOKE CONNECT ON DATABASE $quoted_db FROM PUBLIC;"; then
      die "Could not revoke PUBLIC CONNECT on the new database: $(postgres_admin_error)"
    fi
    if ! run_postgres_admin "$DB_NAME" "REVOKE CREATE ON SCHEMA public FROM PUBLIC; ALTER SCHEMA public OWNER TO $quoted_user;"; then
      die "Could not restrict the new database's public schema: $(postgres_admin_error)"
    fi
    add_change "Created PostgreSQL database $DB_NAME owned by $DB_USER, with PUBLIC CONNECT and public-schema CREATE revoked"
  elif [[ $owner != "$DB_USER" ]]; then
    die "PostgreSQL database $DB_NAME already exists and is owned by $owner, not $DB_USER. Left unchanged."
  fi
}

# Logs in as Strata will.
check_database_login() {
  local check_db=postgres
  if [[ -z $DB_FILTER ]]; then check_db=$DB_NAME; fi
  if ! run_psql "$DB_USER" "$DB_PASSWORD" "$check_db" 'SELECT 1;' "$DB_SSLMODE"; then
    die "The PostgreSQL role $DB_USER could not connect with the supplied password/database settings (a role an earlier run made keeps the password given then): $(redact_text "$PSQL_ERR" "$DB_PASSWORD")"
  fi
  if [[ $(trim "$PSQL_OUT") != 1 ]]; then
    die "The PostgreSQL role $DB_USER connection check did not answer as expected."
  fi
  add_change "Verified PostgreSQL connection as non-superuser role $DB_USER"
}

# Finds the psql of the system for the connections of this run.
find_psql() {
  PSQL_BIN=$(command -v psql || true)
  if [[ -z $PSQL_BIN ]]; then die 'psql was not found. Install postgresql-client and rerun.'; fi
}

# The version of the PostgreSQL that is worked with, as server_version_num gives it (170012), in REPLY_VALUE.
ask_postgres_version() {
  if ! run_postgres_admin postgres 'SHOW server_version_num;'; then die "Could not ask PostgreSQL for its version: $(postgres_admin_error)"; fi
  REPLY_VALUE=$(trim "$PSQL_OUT")
}

invoke_postgres_step() {
  # review: provisioning SQL creates a LOGIN role and a database owned by it; CREATEDB only when dbfilter or list_db needs it; an existing role or database is never altered.
  local version problem
  if (( PG_INSTALL )); then install_postgres_packages; fi
  find_psql
  ask_postgres_version
  version=$REPLY_VALUE
  problem=$(postgres_version_problem "$version")
  if [[ -n $problem ]]; then warn "$problem Bring it up to date (apt-get update; apt-get upgrade) as soon as you can."; fi
  ensure_database_role
  if [[ -z $DB_FILTER ]]; then ensure_strata_database "$version"; fi
  check_database_login
}

# How many MB of PostgreSQL's disk that user's temporary files may take, in REPLY_VALUE: a quarter of what is free there, for
# PostgreSQL counts each of its processes by itself and builds a large index with up to three; and never more than 50 GB, which
# is what the server advises. A disk of another computer cannot be looked at from here: 10 GB.
restore_disk_limit() {
  local folder free=''
  REPLY_VALUE=10240
  if (( ! (PG_INSTALL || PG_PEER) )) && ! is_loopback_address "$DB_HOST"; then return 0; fi
  if ! run_postgres_admin postgres 'SHOW data_directory;'; then return 0; fi
  folder=$(trim "$PSQL_OUT")
  if [[ $folder != /* || ! -d $folder ]]; then return 0; fi
  free=$(df -Pm -- "$folder" 2>/dev/null | awk 'NR == 2 { print $4 }' || true)
  if [[ ! $free =~ ^[0-9]+$ ]]; then return 0; fi
  REPLY_VALUE=$((free / 4))
  if (( REPLY_VALUE > 51200 )); then REPLY_VALUE=51200; fi
  if (( REPLY_VALUE < 100 )); then REPLY_VALUE=100; fi
}

# Whether the role that has that name already may be taken: the server would, and nobody but Strata's own user is a member of
# it. One an installation with another user of PostgreSQL uses would lose its password. Takes both names as SQL texts; what
# speaks against it is in PSQL_OUT.
restore_user_is_free() {
  local restore_literal=$1 user_literal=$2
  ask_why_not_restore_as "$restore_literal"
  if [[ -n $PSQL_OUT ]]; then return 1; fi
  if ! run_postgres_admin postgres "SELECT 'another role is a member of it' FROM pg_catalog.pg_auth_members WHERE roleid = (SELECT oid FROM pg_catalog.pg_roles WHERE rolname = $restore_literal) AND pg_catalog.pg_get_userbyid(member) NOT IN ($user_literal, current_user) LIMIT 1;"; then
    die "Could not inspect PostgreSQL role $RESTORE_USER: $(postgres_admin_error)"
  fi
  PSQL_OUT=$(trim "$PSQL_OUT")
  [[ -z $PSQL_OUT ]]
}

# Asks, as Strata's own user, what the server asks before each restore. The answer is in PSQL_OUT, empty when all is well.
ask_why_not_restore_as() {
  local restore_literal=$1
  if ! run_psql "$DB_USER" "$DB_PASSWORD" postgres "SELECT COALESCE(($RESTORE_USER_QUESTION$restore_literal), 'PostgreSQL knows no such user');"; then
    die "PostgreSQL role $DB_USER could not ask about $RESTORE_USER: $PSQL_ERR"
  fi
  PSQL_OUT=$(trim "$PSQL_OUT")
}

# Makes the PostgreSQL user the database manager brings backups back as, with a password nobody sees, and leaves both for the
# settings in RESTORE_USER and RESTORE_PASSWORD.
# review: a backup is SQL somebody else may have written, and it runs as this user: it may log in and nothing else, and is a
# member of nothing. Strata's own user is made a member of IT, which is what the server needs to take over what it made.
# Before PostgreSQL 15 the server brings no backup back as any user (RESTORE_USER_QUESTION), so none is made there.
invoke_restore_user_step() {
  local restore_literal quoted_restore user_literal quoted_user verifier made='Created'
  find_psql
  ask_postgres_version
  if [[ ! $REPLY_VALUE =~ ^[0-9]{5,6}$ ]] || (( REPLY_VALUE < 150000 )); then
    warn "Strata brings no backup back before PostgreSQL 15, and this one says it is '$REPLY_VALUE': no user was made for that, and everything else goes on. Backups are made all the same. With version 15 or newer, run this installer again and it asks once more."
    return 0
  fi
  RESTORE_USER="${DB_USER:0:55}_restore"
  quote_sql_literal "$RESTORE_USER"; restore_literal=$REPLY_VALUE
  quote_identifier "$RESTORE_USER"; quoted_restore=$REPLY_VALUE
  quote_sql_literal "$DB_USER"; user_literal=$REPLY_VALUE
  quote_identifier "$DB_USER"; quoted_user=$REPLY_VALUE
  make_random_password
  RESTORE_PASSWORD=$REPLY_VALUE
  make_scram_verifier "$RESTORE_PASSWORD"
  quote_sql_literal "$REPLY_VALUE"; verifier=$REPLY_VALUE
  if ! run_postgres_admin postgres "SELECT count(*) FROM pg_catalog.pg_roles WHERE rolname = $restore_literal;"; then die "Could not inspect PostgreSQL roles: $(postgres_admin_error)"; fi
  if [[ $(trim "$PSQL_OUT") == 0 ]]; then
    if ! run_postgres_admin postgres "BEGIN; CREATE ROLE $quoted_restore LOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS PASSWORD $verifier; GRANT $quoted_restore TO $quoted_user; COMMIT;"; then die "Could not create PostgreSQL role $RESTORE_USER: $(postgres_admin_error)"; fi
  elif restore_user_is_free "$restore_literal" "$user_literal"; then
    made='Took over'
    if ! run_postgres_admin postgres "ALTER ROLE $quoted_restore PASSWORD $verifier;"; then die "Could not give PostgreSQL role $RESTORE_USER a password: $(postgres_admin_error)"; fi
  else
    warn "PostgreSQL has a role $RESTORE_USER that cannot be used to bring backups back: $PSQL_OUT. It was left unchanged, and the database manager brings no backup back until db_restore_user and db_restore_password name one (README.md, \"The database manager\")."
    RESTORE_USER=''
    return 0
  fi
  add_change "$made PostgreSQL role $RESTORE_USER (LOGIN and no other right), as which the database manager brings backups back; $DB_USER is a member of it"
  limit_restore_user "$quoted_restore"
  check_restore_user "$restore_literal"
}

# Bounds the temporary files of that user and keeps it from filling PostgreSQL's own log, which only a superuser of PostgreSQL may do.
limit_restore_user() {
  local quoted_restore=$1 limits
  restore_disk_limit
  limits="ALTER ROLE $quoted_restore SET temp_file_limit = '${REPLY_VALUE}MB'; ALTER ROLE $quoted_restore SET log_min_messages = 'fatal';"
  if run_postgres_admin postgres "$limits"; then
    add_change "Bounded the temporary files of $RESTORE_USER to $REPLY_VALUE MB of PostgreSQL's disk (temp_file_limit), and what it writes in PostgreSQL's log (log_min_messages)"
  else
    warn "What $RESTORE_USER may take of PostgreSQL's disk while it works is not bounded: $(postgres_admin_error). A superuser of PostgreSQL can: $limits"
  fi
}

# Refuses the user unless the server would bring a backup back as it, and logs in as it once.
check_restore_user() {
  ask_why_not_restore_as "$1"
  if [[ -n $PSQL_OUT ]]; then die "Strata would bring no backup back as PostgreSQL role $RESTORE_USER: $PSQL_OUT."; fi
  if ! run_psql "$RESTORE_USER" "$RESTORE_PASSWORD" postgres 'SELECT 1;'; then
    warn "$RESTORE_USER cannot log in to PostgreSQL yet, perhaps for want of a line in pg_hba.conf, so no backup can be brought back: $PSQL_ERR"
  fi
}

redis_config_can_be_set() {
  local acl_count
  if [[ ! -e $REDIS_CONFIG ]]; then return 0; fi
  if [[ -L $REDIS_CONFIG || ! -f $REDIS_CONFIG ]]; then return 1; fi
  acl_count=$(grep -Ec '^[[:space:]]*aclfile[[:space:]]' -- "$REDIS_CONFIG" || true)
  if (( acl_count > 0 )); then
    if (( acl_count == 1 )) && grep -Eq "^[[:space:]]*aclfile[[:space:]]+${REDIS_ACL_FILE}[[:space:]]*$" -- "$REDIS_CONFIG"; then
      return 0
    fi
    return 1
  fi
  if grep -Eq '^[[:space:]]*user[[:space:]]' -- "$REDIS_CONFIG"; then return 1; fi
  return 0
}

# The one Redis user of Strata, as Redis' own rules: it may log in, choose its database, and send and hear messages on
# Strata's channels (src/server/RedisBridge.cpp); no key, no setting, no script, no other channel.
redis_user_rules() {
  local user=$1 hash=$2 version=$3 channels=''
  # Rules for channels came with Redis 6.2; before it a user hears every channel, and a rule for them keeps Redis from starting.
  if (( ${version%%.*} > 6 || (${version%%.*} == 6 && ${version#*.} >= 2) )); then channels=' resetchannels &strata:*'; fi
  printf 'user default off\nuser %s on #%s resetkeys%s -@all +auth +hello +ping +select +publish +subscribe +unsubscribe\n' "$user" "$hash" "$channels"
}

# Puts new text in the place of a file in /etc/redis. Redis' own account may write in that folder, so nothing is opened,
# given away or opened up by its name there: the text is finished in /etc, which is root's, and moved over the old name.
replace_redis_file() {
  local target=$1 text=$2
  REDIS_ACL_TEMP=$(mktemp "$REDIS_WORK_DIR/strata-redis.XXXXXXXXXX") || die "Could not create a temporary file in $REDIS_WORK_DIR."
  if ! printf '%s' "$text" > "$REDIS_ACL_TEMP" || ! chown root:redis -- "$REDIS_ACL_TEMP" ||
     ! chmod 0640 -- "$REDIS_ACL_TEMP" || ! mv -fT -- "$REDIS_ACL_TEMP" "$target"; then
    die "Could not write $target."
  fi
  REDIS_ACL_TEMP=''
}

configure_redis_acl() {
  local user=$1 password=$2 version=$3 hash rules settings
  if [[ ! $user =~ ^[A-Za-z0-9._-]{1,64}$ ]]; then die "Redis ACL user name is not valid: $user"; fi
  if ! getent group redis >/dev/null; then die 'The redis-server package did not create the redis group.'; fi
  if ! command -v sha256sum >/dev/null 2>&1; then die 'sha256sum is needed to configure Redis.'; fi
  if [[ -L $REDIS_ACL_FILE || -L $REDIS_CONFIG || ! -f $REDIS_CONFIG ]]; then
    die "Refusing to replace Redis configuration that is a symbolic link or missing: $REDIS_CONFIG"
  fi
  redis_config_can_be_set || die "The existing $REDIS_CONFIG defines other users or an aclfile; refusing to overwrite them."
  hash=$(printf '%s' "$password" | sha256sum | awk '{print $1}') || die 'Could not hash the generated Redis password.'
  if [[ ! $hash =~ ^[0-9a-f]{64}$ ]]; then die 'Could not hash the generated Redis password.'; fi
  rules=$(redis_user_rules "$user" "$hash" "$version"; printf x)
  replace_redis_file "$REDIS_ACL_FILE" "${rules%x}"
  if ! grep -Eq "^[[:space:]]*aclfile[[:space:]]+${REDIS_ACL_FILE}[[:space:]]*$" -- "$REDIS_CONFIG"; then
    settings=$(dd if="$REDIS_CONFIG" iflag=nofollow status=none && printf x) || die "Could not read $REDIS_CONFIG."
    replace_redis_file "$REDIS_CONFIG" "${settings%x}"$'\n# Strata installer: authenticate Redis clients with the dedicated ACL user.\naclfile '"$REDIS_ACL_FILE"$'\n'
  fi
  add_change "Configured Redis ACL user $user with a generated password: it may only send and hear Strata's messages (default user disabled)"
}

invoke_redis_step() {
  if (( REDIS_INSTALL )); then
    apt_update_once
    local candidate candidate_major
    candidate=$(LC_ALL=C apt-cache policy redis-server 2>/dev/null | awk '/Candidate:/ { print $2; exit }' || true)
    candidate_major=${candidate#*:} # Debian writes 5:7.0.15-1, with a number of its own before the version
    candidate_major=${candidate_major%%.*}
    if [[ $candidate_major =~ ^[0-9]+$ ]] && (( candidate_major < 6 )); then
      die 'Redis 6 or newer is needed for an ACL user with a password; refusing to install an older unauthenticated Redis.'
    fi
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends redis-server
    add_change 'Installed redis-server package with apt'
    if command -v systemctl >/dev/null 2>&1; then systemctl stop redis-server >/dev/null 2>&1 || true; fi
    local redis_version
    redis_version=$(redis-server --version 2>/dev/null | sed -n 's/.*v=\([0-9][0-9]*\.[0-9][0-9]*\)\..*/\1/p' | head -n 1 || true)
    if [[ -z $redis_version ]] || (( ${redis_version%%.*} < 6 )); then
      die 'Redis 6 or newer is needed for an ACL user with a password; refusing to leave the installed Redis unauthenticated.'
    fi
    configure_redis_acl "$REDIS_USER" "$REDIS_PASSWORD" "$redis_version"
    if command -v systemctl >/dev/null 2>&1; then
      systemctl enable redis-server
      systemctl restart redis-server
      local attempt=0
      while ! systemctl is-active --quiet redis-server; do
        attempt=$((attempt + 1))
        if (( attempt >= 30 )); then die 'redis-server did not become active with its ACL configuration.'; fi
        sleep 0.5
      done
      add_change 'Enabled and restarted the distribution redis-server service with the ACL file'
    fi
    if command -v redis-cli >/dev/null 2>&1; then
      if ! ( export REDISCLI_AUTH="$REDIS_PASSWORD"; redis-cli -h 127.0.0.1 -p 6379 --user "$REDIS_USER" ping 2>/dev/null ) | grep -qx PONG; then
        die 'The generated Redis ACL user could not ping the local Redis server.'
      fi
      local publish_reply
      if ! publish_reply=$( ( export REDISCLI_AUTH="$REDIS_PASSWORD"; redis-cli -h 127.0.0.1 -p 6379 --user "$REDIS_USER" PUBLISH strata:installer:check x ) 2>/dev/null ) || [[ ! $publish_reply =~ ^[0-9]+$ ]]; then
        die 'The generated Redis ACL user could not publish to channels on the local Redis server.'
      fi
      local refused_reply
      refused_reply=$( ( export REDISCLI_AUTH="$REDIS_PASSWORD"; redis-cli -h 127.0.0.1 -p 6379 --user "$REDIS_USER" DBSIZE ) 2>&1 || true)
      if [[ $refused_reply != *NOPERM* ]]; then
        die 'The generated Redis ACL user may run commands Strata does not need; refusing to go on with it.'
      fi
    fi
  fi
  if [[ -n $REDIS_URL ]]; then
    add_change "Redis: wrote shared Redis settings for $REDIS_URL to strata.conf"
    if (( ! REDIS_INSTALL )); then show_redis_user_rule; fi
  else
    add_change 'Redis: shared Redis settings left out of strata.conf'
  fi
}

# Removes an installer-made program copy after checking it is a real root-owned folder.
remove_program_copy() {
  local path=$1 owner
  if [[ ! -e $path && ! -L $path ]]; then return 0; fi
  if [[ -L $path || ! -d $path ]]; then warn "Refusing to remove a program folder that is not a real folder: $path"; return 1; fi
  read -r owner < <(stat -c '%u' -- "$path")
  if [[ $owner != 0 ]]; then warn "Refusing to remove a program folder not owned by root: $path"; return 1; fi
  rm -rf -- "$path"
}

copy_release_to_staging() {
  local stamp stage group=root rel parent hash stale
  if (( HAS_SERVICE_ACCOUNT )); then group=$SERVICE_GROUP; fi
  stamp="$(date -u +%Y%m%d%H%M%S).$$.$RANDOM"
  stage="$PROGRAM_PARENT/program.new.$stamp"
  ensure_plain_directory "$PROGRAM_PARENT" root "$group" 0750
  for stale in "$PROGRAM_PARENT"/program.new.* "$PROGRAM_PARENT"/program.failed.*; do
    [[ -e $stale || -L $stale ]] || continue
    remove_program_copy "$stale" || die "Could not remove stale program folder: $stale"
    add_change "Removed stale program folder $stale"
  done
  install -d -m 0750 -o root -g "$group" -- "$stage"
  STAGED_PROGRAM=$stage
  for rel in "${RELEASE_FILES[@]}"; do
    if [[ ! -f "$RELEASE_ROOT/$rel" || -L "$RELEASE_ROOT/$rel" ]]; then
      die "Release file disappeared or became a symbolic link: $RELEASE_ROOT/$rel"
    fi
    parent=${rel%/*}
    if [[ $parent != "$rel" ]]; then
      install -d -m 0750 -o root -g "$group" -- "$stage/$parent"
    fi
    cp -a -- "$RELEASE_ROOT/$rel" "$stage/$rel"
    if [[ -L $stage/$rel || ! -f $stage/$rel ]]; then
      die "Staged release entry is not a regular file: $stage/$rel"
    fi
    hash=$(sha256sum < "$stage/$rel") || die "Could not hash staged file $rel."
    if [[ ${hash%% *} != "${RELEASE_HASHES[$rel]}" ]]; then
      die "Staged release file $rel does not match its SHA-256."
    fi
  done
  write_allowed_apps "$stage"
  chown -Rh root:"$group" -- "$stage"
  chmod -R u=rwX,g=rX,o= -- "$stage"
  chmod 0750 -- "$stage/strata"
  add_change "Staged Strata release from $RELEASE_ROOT at $stage"
}

validate_secure_root_executable() {
  local exe=$1 what=$2
  validate_root_only_ancestors "$exe" "$what"
  if [[ ! -f $exe || $(stat -c '%h' -- "$exe") != 1 ]]; then die "$what is not a regular file with one name: $exe"; fi
  if [[ ! -x $exe ]]; then die "$what is not executable: $exe"; fi
}

# Has Strata seal the new master password into a settings file, as the service's account when there is one: whatever the
# command makes in the data folder is then the service's, and root never works in a folder the service writes. The account
# may not write among the settings, so it gets a copy in a folder of its own, and only the sealed password is taken back.
seal_master_password() {
  local exe=$1 temp=$2 work=$2 output status sealed
  local -a as_service=()
  if (( HAS_SERVICE_ACCOUNT )); then
    SEALING_DIR=$(mktemp -d "$CONFIG_DIR/sealing.XXXXXXXXXX") || die "Could not create a folder in $CONFIG_DIR."
    work=$SEALING_DIR/strata.conf
    cat "$temp" > "$work"
    chown -h "$SERVICE_USER:$SERVICE_GROUP" -- "$work" "$SEALING_DIR"
    as_service=(setsid --wait runuser -u "$SERVICE_USER" -- env HOME="$SERVICE_HOME")
  fi
  # The password goes through a pipe, never on a command line.
  if output=$(cd / && printf '%s\n%s\n' "$NEW_ADMIN_PASSWORD" "$NEW_ADMIN_PASSWORD" | ${as_service[@]+"${as_service[@]}"} "$exe" master-password -c "$work" 2>&1); then
    status=0
  else
    status=$?
  fi
  if (( status != 0 )); then die "strata master-password failed: $(redact_text "$output" "$NEW_ADMIN_PASSWORD")"; fi
  if (( HAS_SERVICE_ACCOUNT )); then
    chown -h root:root -- "$SEALING_DIR"
    chmod 0700 -- "$SEALING_DIR"
    sealed=$(dd if="$work" iflag=nofollow status=none) || die 'Could not read the sealed master password back.'
    take_sealed_password "$temp" "$sealed"
    rm -rf -- "$SEALING_DIR"
    SEALING_DIR=''
    assert_data_of_service
  fi
}

# Refuses data that belongs to another account than the service's: Strata could not use it. It is named, never given away.
assert_data_of_service() {
  local foreign
  foreign=$(find "${NEWCFG[data_dir]}" -mindepth 1 ! -user "$SERVICE_USER" -print -quit) || die "Could not look through ${NEWCFG[data_dir]}."
  if [[ -n $foreign ]]; then
    die "This belongs to another account than $SERVICE_USER, so Strata could not use it: $(printf '%q' "$foreign"). Give it to $SERVICE_USER, or remove it if it is an empty folder an earlier run made, and run this again."
  fi
}

# Puts the sealed password of a settings file the service's account wrote into root's own, and refuses any other change.
take_sealed_password() {
  local file=$1 sealed=$2 name='^[[:space:]]*admin_passwd[[:space:]]*[=:]' line LC_ALL=C
  line=$(printf '%s\n' "$sealed" | grep -E "$name" || true)
  if [[ ! $line =~ ^[[:space:]]*admin_passwd[[:space:]]*[=:][[:space:]]*\$argon2id\$v=[0-9]+\$m=[0-9]+,t=[0-9]+,p=[0-9]+\$[A-Za-z0-9+/]+\$[A-Za-z0-9+/]+[[:space:]]*$ ]]; then
    die 'strata master-password did not leave one sealed password in the settings.'
  fi
  if [[ $(grep -Ev "$name|^[[:space:]]*$" -- "$file") != "$(printf '%s\n' "$sealed" | grep -Ev "$name|^[[:space:]]*$")" ]]; then
    die 'Other settings changed while the master password was sealed; refusing them.'
  fi
  printf '%s\n' "$sealed" > "$file"
}

new_prepared_configuration() {
  local old_text='' temp group=root mode=0600 exe
  if (( EXISTING_CONFIG )); then # not read is not empty: every setting this installer does not know would be lost
    old_text=$(cat -- "$CONFIG_PATH" && printf x) || die "Could not read the present settings: $CONFIG_PATH"
    old_text=${old_text%x}
  fi
  if (( ! CFG_BUILT )); then
    take_present_settings
    CFG_BUILT=1
  fi
  record_connection_answers
  if [[ -n $STAGED_PROGRAM || -f $PROGRAM_DIR/apps.allowed ]]; then
    NEWCFG[apps_allowed]="$PROGRAM_DIR/apps.allowed"
  elif [[ -z ${NEWCFG[apps_allowed]-} ]]; then
    unset 'NEWCFG[apps_allowed]' # a program from before there was a list
  fi
  NEWCFG[pg_path]=$(postgres_programs)
  if [[ -z ${NEWCFG[pg_path]} ]]; then
    warn "No pg_dump and pg_restore that only root can change were found, so the database manager can make no backups. Install postgresql-client and run this again."
  fi
  temp="$CONFIG_DIR/strata.conf.new.$$.$RANDOM"
  TEMP_CONFIG=$temp
  build_config_file "$old_text" "$temp"
  if (( HAS_SERVICE_ACCOUNT )); then group=$SERVICE_GROUP; mode=0640; fi
  chown root:"$group" -- "$temp"
  chmod "$mode" -- "$temp"
  if (( CHANGE_ADMIN )); then
    exe="$PROGRAM_DIR/strata"
    if [[ -n $STAGED_PROGRAM ]]; then exe="$STAGED_PROGRAM/strata"; fi
    validate_secure_root_executable "$exe" 'Strata executable used by master-password'
    seal_master_password "$exe" "$temp"
    chown root:"$group" -- "$temp"
    chmod "$mode" -- "$temp"
  fi
}

# Switches the service off, so that no start of the computer runs half an update, and stops it in whatever state it is: one
# systemd is about to start again counts as not active, and would come back in the middle.
stop_strata_service() {
  local attempt=0
  SERVICE_TOUCHED=1
  if (( SERVICE_WAS_ENABLED )); then systemctl disable "$SERVICE_NAME"; fi
  systemctl stop "$SERVICE_NAME"
  while [[ $(service_state) != inactive && $(service_state) != failed ]]; do
    attempt=$((attempt + 1))
    if (( attempt >= 40 )); then die "The systemd unit $SERVICE_NAME did not stop."; fi
    sleep 0.5
  done
}

# Whether a program on this computer takes connections at this address and port.
port_answers() {
  ( exec 3<> "/dev/tcp/$1/$2" ) 2>/dev/null
}

# Notes that the new version is about to open the database, and may from now on have changed one that held something. Of a new
# program that is noted on disk too, until a run finishes: the next one has to know that the program put back may be too old.
note_possible_migration() {
  if (( ! EXISTING_SERVICE && DATABASE_WAS_EMPTY )); then return 0; fi
  MIGRATION_MAY_HAVE_RUN=1
  if (( DO_STRATA )); then leave_mark "$MIGRATION_MARK"; fi
}

# Takes back what is noted for the run after this one, as far as this run has settled it.
remove_marks() {
  if (( DO_STRATA || (DO_SERVICE && SERVICE_SHOULD_RUN) )); then rm -f -- "$STATE_ROOT/$MIGRATION_MARK"; fi
  if (( DO_SERVICE && ! PROGRAM_MAY_BE_OLDER )); then rm -f -- "$STATE_ROOT/$SERVING_MARK"; fi
}

# Finds where Strata answers on this computer with the settings of this run, in own_address and own_port of the caller, and
# refuses to go on while another program has that port, or the one where the certificate authority of ACME asks.
assert_port_free() {
  local port
  local -a ports
  mapfile -t ports < <(listening_ports)
  own_port=${ports[0]}
  own_address=$(effective_setting http_interface '')
  case "$own_address" in ''|0.0.0.0|localhost) own_address=127.0.0.1 ;; ::) own_address=::1 ;; esac
  for port in "${ports[@]}"; do
    if ! port_answers "$own_address" "$port"; then continue; fi
    if [[ $port == "$own_port" ]]; then
      die "Another program on this computer already has port $port, so Strata cannot start. Stop it, or run this again and give another HTTP port."
    fi
    die "Another program on this computer already has port $port, where the certificate authority asks (ACME), so Strata cannot start. Stop it, or run this again and choose another kind of HTTPS."
  done
}

# Starts the service and waits until Strata answers. One that ends instead has failed; one that runs without answering is only
# said, because a first start on a large database works on it for a while.
start_strata_service() {
  local attempt own_address own_port
  assert_port_free
  note_possible_migration
  SERVICE_TOUCHED=1
  systemctl start "$SERVICE_NAME"
  for ((attempt = 0; attempt < 240; attempt++)); do
    sleep 0.5
    if ! systemctl is-active --quiet "$SERVICE_NAME"; then
      die "Strata ended shortly after starting. What it said: journalctl -u $SERVICE_NAME -n 50"
    fi
    if (( attempt >= 8 )) && port_answers "$own_address" "$own_port"; then return 0; fi
  done
  warn "Strata runs, but does not answer on port $own_port yet after two minutes. With a large database a first start takes longer; look again with: systemctl status $SERVICE_NAME"
}

effective_setting() {
  local key=$1 fallback=${2-}
  if [[ -n ${NEWCFG[$key]+set} ]]; then
    printf '%s' "${NEWCFG[$key]}"
  else
    existing_value "$key" "$fallback"
  fi
}

# The folders the service may write in: its home (Strata's own certificate), the data with its logs of crashes, the files
# and the secrets, and nothing else. Its other logs go to the journal.
service_write_folders() {
  local folders=("$SERVICE_HOME" "$(effective_setting data_dir "$STATE_ROOT/data")" "$(effective_setting secrets_dir "$STATE_ROOT/secrets")") files
  files=$(effective_setting files_dir '')
  if [[ -n $files ]]; then folders+=("$files"); fi
  printf '%s' "${folders[*]}"
}

# Refuses a program, apps or configuration folder in which anyone but root may change one entry.
assert_program_root_only() {
  local found
  validate_root_only_ancestors "$PROGRAM_DIR" 'The program folder'
  validate_root_only_ancestors "$CONFIG_DIR" 'The settings folder'
  # A link among the settings (a certificate's, say) is root's choice; the program is copied without any.
  found=$(find "$PROGRAM_DIR" "$CONFIG_DIR" \( -type l -path "$PROGRAM_DIR/*" -o ! -type l \( ! -uid 0 -o -perm /022 \) \) -print -quit) || die "Could not look through $PROGRAM_DIR and $CONFIG_DIR."
  if [[ -n $found ]]; then die "Only root may be able to change what Strata runs, and others can change this: $found"; fi
}

# Whether the service opens a port below 1024, for Strata itself or for a certificate authority's question.
service_needs_low_port() {
  local port acme_directory acme_port
  port=$(effective_setting http_port 8700)
  if [[ $port =~ ^[0-9]+$ ]] && (( 10#$port < 1024 )); then return 0; fi
  acme_directory=$(effective_setting acme_directory '')
  if [[ -n $acme_directory ]]; then
    acme_port=$(existing_value acme_http_port 80)
    if [[ ! $acme_port =~ ^[0-9]+$ ]] || (( 10#$acme_port < 1024 )); then return 0; fi
  fi
  return 1
}

# The unit of the service.
# review: strict systemd hardening; CAP_NET_BIND_SERVICE is granted only for a low HTTP or ACME port.
# review: three quarters of the memory leave room for PostgreSQL on the same computer; link-local and the clouds' metadata
# addresses, which hand out the machine's own keys, are closed to the service. memfd_create is named because an app's library
# is loaded from a sealed copy in memory (465).
service_unit_text() {
  cat <<EOF
[Unit]
Description=Strata server
Wants=network-online.target
After=network-online.target postgresql.service

[Service]
Type=simple
User=$SERVICE_USER
Group=$SERVICE_GROUP
WorkingDirectory=$STATE_ROOT
Environment=HOME=$SERVICE_HOME
ExecStart=$PROGRAM_DIR/strata serve -c $CONFIG_PATH
Restart=on-failure
RestartSec=5
UMask=0077
NoNewPrivileges=true
PrivateTmp=true
PrivateDevices=true
ProtectHome=true
ProtectSystem=strict
ReadWritePaths=$(service_write_folders)
ProtectClock=true
ProtectHostname=true
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectKernelLogs=true
ProtectControlGroups=true
ProtectProc=invisible
RestrictNamespaces=true
RestrictAddressFamilies=AF_UNIX AF_INET AF_INET6
RestrictSUIDSGID=true
LockPersonality=true
RestrictRealtime=true
RemoveIPC=true
MemoryDenyWriteExecute=true
MemoryMax=75%
TasksMax=2048
LimitNOFILE=65536
LimitCORE=0
IPAddressDeny=link-local multicast fd00:ec2::254/128
SystemCallFilter=@system-service memfd_create
SystemCallArchitectures=native
$(if service_needs_low_port; then printf 'AmbientCapabilities=CAP_NET_BIND_SERVICE\nCapabilityBoundingSet=CAP_NET_BIND_SERVICE'; else printf 'CapabilityBoundingSet='; fi)

[Install]
WantedBy=multi-user.target
EOF
}

# Writes the unit in the place of the one there is, which is kept for a rollback.
register_strata_service() {
  local temp="$UNIT_PATH.new.$$.$RANDOM"
  UNIT_TEMP=$temp
  if [[ -L $UNIT_PATH ]]; then die "Refusing to replace a symbolic-link systemd unit: $UNIT_PATH"; fi
  if [[ -f $UNIT_PATH ]]; then
    OLD_UNIT_TEXT=$(cat "$UNIT_PATH"; printf x)
    OLD_UNIT_TEXT=${OLD_UNIT_TEXT%x}
    HAD_OLD_UNIT=1
  else
    OLD_UNIT_TEXT=''
    HAD_OLD_UNIT=0
  fi
  service_unit_text > "$temp"
  chown -h root:root -- "$temp"
  chmod 0644 -- "$temp"
  mv -f -- "$temp" "$UNIT_PATH"
  UNIT_TEMP=''
  if (( ! EXISTING_SERVICE )); then
    SERVICE_REGISTERED_THIS_RUN=1
  else
    UNIT_APPLIED=1
  fi
  systemctl daemon-reload
  if (( ! EXISTING_SERVICE )); then
    add_change "Installed systemd unit $UNIT_PATH (User=$SERVICE_USER, Restart=on-failure)"
  else
    add_change "Refreshed systemd unit $UNIT_PATH (User=$SERVICE_USER, Restart=on-failure)"
  fi
}

switch_program_files() {
  local rollback
  if [[ -z $STAGED_PROGRAM || ! -d $STAGED_PROGRAM ]]; then die 'No staged Strata release is available.'; fi
  rollback="$PROGRAM_DIR.rollback.$(date -u +%Y%m%d%H%M%S).$$.$RANDOM"
  PROGRAM_HAD_OLD=0
  if [[ -d $PROGRAM_DIR ]]; then
    mv -- "$PROGRAM_DIR" "$rollback"
    PROGRAM_HAD_OLD=1
    PROGRAM_SWITCH=1
    PROGRAM_ROLLBACK=$rollback
    add_change "Moved the active Strata program aside to $rollback"
  else
    PROGRAM_SWITCH=1
    PROGRAM_ROLLBACK=$rollback
  fi
  mv -- "$STAGED_PROGRAM" "$PROGRAM_DIR"
  STAGED_PROGRAM=''
  add_change "Activated Strata program at $PROGRAM_DIR"
}

switch_configuration() {
  if [[ -z $TEMP_CONFIG || ! -f $TEMP_CONFIG ]]; then die 'Prepared configuration is missing.'; fi
  HAD_OLD_CONFIG=0
  if [[ -f $CONFIG_PATH ]]; then
    OLD_CONFIG_TEXT=$(cat "$CONFIG_PATH"; printf x)
    OLD_CONFIG_TEXT=${OLD_CONFIG_TEXT%x}
    HAD_OLD_CONFIG=1
    save_previous_configuration
  fi
  mv -f -- "$TEMP_CONFIG" "$CONFIG_PATH"
  CONFIG_APPLIED=1
  protect_config_file "$CONFIG_PATH"
  TEMP_CONFIG=''
  add_change "Wrote Strata configuration at $CONFIG_PATH (owner root, group $(if (( HAS_SERVICE_ACCOUNT )); then printf '%s' "$SERVICE_GROUP"; else printf root; fi), mode $(if (( HAS_SERVICE_ACCOUNT )); then printf 0640; else printf 0600; fi))"
}

# Runs the installed program once with these arguments, as the service's account when there is one.
run_strata_as_service() {
  local as_service=()
  # setsid: a program of the service's account that shares root's terminal can type into it.
  if (( HAS_SERVICE_ACCOUNT )); then as_service=(setsid --wait runuser -u "$SERVICE_USER" -- env HOME="$SERVICE_HOME"); fi
  ( cd "$STATE_ROOT" && ${as_service[@]+"${as_service[@]}"} "$PROGRAM_DIR/strata" "$@" )
}

# Has Strata set the administrator's password, before the server starts and anybody can be let in. When that fails, the install
# goes on, and show_first_login says how to set it. printf is bash's own, so the password is on no command line.
set_administrator_password() {
  local output password=$ADMINISTRATOR_PASSWORD
  ADMINISTRATOR_PASSWORD=''
  if [[ -z $password ]]; then return 0; fi
  note_possible_migration
  if output=$(printf '%s\n' "$password" | run_strata_as_service passwd admin -c "$CONFIG_PATH" 2>&1); then
    ADMINISTRATOR_PASSWORD_SET=1
    add_change "Set the password of Strata's administrator (login admin)"
  else
    warn "The password of Strata's administrator was not set: $output"
  fi
}

invoke_explicit_upgrade() {
  # review: prepare-database is Strata's internal one-shot open/install/upgrade command; confirm it is intended for installer use.
  if [[ -z $UPGRADE_APPS ]]; then return 0; fi
  if [[ ! -x "$PROGRAM_DIR/strata" ]]; then die 'Strata executable is missing for --upgrade.'; fi
  note_possible_migration
  local output
  if ! output=$(printf '{}\n' | run_strata_as_service prepare-database -c "$CONFIG_PATH" --upgrade "$UPGRADE_APPS" 2>&1); then
    die "strata prepare-database --upgrade failed: $output"
  fi
  add_change "Ran strata prepare-database --upgrade for apps: $UPGRADE_APPS"
}

validate_plan_mount_folders() {
  local addons client
  addons=$(effective_setting addons_path "$PROGRAM_DIR/apps")
  client=$(effective_setting client_dir "$PROGRAM_DIR/client")
  validate_admin_only_program_folder "$addons" 'addons_path'
  validate_admin_only_program_folder "$client" 'client_dir'
}

# Fills DATABASES with every database of the role backup_databases connects as.
list_owned_databases() {
  local user_literal list_sql name manager
  manager_database_name "$db_user"
  manager=$REPLY_VALUE
  quote_sql_literal "$db_user"
  user_literal=$REPLY_VALUE
  list_sql="SELECT encode(convert_to(datname, 'UTF8'), 'hex') FROM pg_database WHERE datallowconn AND NOT datistemplate AND datconnlimit <> -2 AND pg_get_userbyid(datdba) = $user_literal ORDER BY datname;"
  if ! run_psql "$db_user" "$db_pass" postgres "$list_sql" "$db_ssl" "$db_host" "$db_port"; then
    die "Could not list databases for the required backup: $(redact_text "$PSQL_ERR" "$db_pass")"
  fi
  # As hexadecimal digits, so that a name with a line break in it cannot pass for two.
  while IFS= read -r name; do
    if [[ -z $name ]]; then continue; fi
    decode_hexadecimal_name "$name"
    if is_unfinished_database "$REPLY_VALUE"; then continue; fi
    if [[ $REPLY_VALUE != "$manager" ]]; then validate_plain_database_name "$REPLY_VALUE"; fi
    DATABASES+=("$REPLY_VALUE")
  done <<< "$PSQL_OUT"
}

# Makes the folder for backups, or checks that nobody but root gets into the one there is.
ensure_backup_folder() {
  local owner group mode
  if [[ -L $BACKUP_DIR ]]; then die "Refusing a symbolic-link backup folder: $BACKUP_DIR"; fi
  if [[ ! -d $BACKUP_DIR ]]; then
    install -d -m 0700 -o root -g root -- "$BACKUP_DIR"
    add_change "Created root-only database backup folder $BACKUP_DIR"
  fi
  if [[ -L $BACKUP_DIR || ! -d $BACKUP_DIR ]]; then die "Database backup folder is not a real folder: $BACKUP_DIR"; fi
  read -r owner group mode < <(stat -c '%u %g %a' -- "$BACKUP_DIR")
  if [[ $owner != 0 || $group != 0 ]] || (( (8#$mode & 0077) != 0 )); then
    die "The database backup folder $BACKUP_DIR must be owned by root and accessible only by root."
  fi
}

# Writes one database into a file only root may read, with the connection backup_databases has read.
backup_one_database() {
  local db=$1 stamp safe out errfile status error_text
  stamp="$(date -u +%Y%m%d%H%M%S).$$.$RANDOM"
  safe=${db//[^A-Za-z0-9_.-]/_}
  out="$BACKUP_DIR/strata-$safe-$stamp.dump"
  BACKUP_TEMP=$out
  errfile=$(mktemp) || die 'Could not create a temporary file for pg_dump errors.'
  PSQL_ERR_FILE=$errfile
  if ( cd /
       # PGDATABASE and not --dbname: libpq reads a --dbname that holds "=" as connection settings, the variable never.
       export PGCONNECT_TIMEOUT=60 PGSSLMODE="$db_ssl" PGDATABASE="$db"
       if [[ -n $db_pass ]]; then export PGPASSWORD="$db_pass"; fi
       exec "$pg_dump" -w -Fc --host="$db_host" --port="$db_port" --username="$db_user" --file="$out"
     ) 2>"$errfile"; then
    status=0
  else
    status=$?
  fi
  error_text=$(cat "$errfile" 2>/dev/null || true)
  rm -f -- "$errfile"
  PSQL_ERR_FILE=''
  if [[ -n $db_pass ]]; then error_text=${error_text//"$db_pass"/[redacted]}; fi
  if (( status != 0 )) || [[ ! -s $out ]]; then
    rm -f -- "$out" 2>/dev/null || true
    BACKUP_TEMP=''
    die "Could not back up PostgreSQL database $db with pg_dump -Fc: $error_text"
  fi
  if [[ -L $out ]]; then die "Refusing a symbolic-link database backup: $out"; fi
  chown -h root:root -- "$out"
  chmod 0600 -- "$out"
  BACKUP_TEMP=''
  BACKUP_FILES+=("$out")
  add_change "Took PostgreSQL backup of database $db with pg_dump -Fc at $out (root only)"
  printf 'PostgreSQL backup written to %s (root only)\n' "$out" >&2
}

# Whether a database has a table of its own. One that is not there yet has none.
database_holds_data() {
  local db=$1 reason
  if run_psql "$db_user" "$db_pass" "$db" "SELECT EXISTS (SELECT 1 FROM pg_catalog.pg_class c JOIN pg_catalog.pg_namespace n ON n.oid = c.relnamespace WHERE c.relkind IN ('r', 'p') AND n.nspname <> 'information_schema' AND n.nspname !~ '^pg_');" "$db_ssl" "$db_host" "$db_port"; then
    case "$(trim "$PSQL_OUT")" in t) return 0 ;; f) return 1 ;; esac
  fi
  reason=$PSQL_ERR
  quote_sql_literal "$db"
  if run_psql "$db_user" "$db_pass" postgres "SELECT count(*) FROM pg_catalog.pg_database WHERE datname = $REPLY_VALUE;" "$db_ssl" "$db_host" "$db_port" &&
     [[ $(trim "$PSQL_OUT") == 0 ]]; then
    return 1
  fi
  die "Could not look whether the database $db already holds data, which would need a backup before Strata starts with it: $(redact_text "$reason" "$db_pass")"
}

# Leaves in DATABASES only those that hold something.
keep_databases_with_data() {
  local db
  local -a holding=()
  for db in "${DATABASES[@]}"; do
    if ! database_holds_data "$db"; then continue; fi
    printf 'The database %s already holds data, which this version of Strata may change: it is backed up first.\n' "$db"
    holding+=("$db")
  done
  DATABASES=("${holding[@]}")
}

# Reads the connection the settings of this run give into the db_ variables of backup_databases.
read_backup_connection() {
  db_host=$(effective_setting db_host localhost)
  db_port=$(effective_setting db_port 5432)
  db_user=$(effective_setting db_user '')
  db_pass=$(effective_setting db_password '')
  db_ssl=$(effective_setting db_sslmode '')
  db_name=$(effective_setting db_name '')
  db_filter=$(effective_setting dbfilter '')
  if [[ -z $db_ssl ]]; then db_ssl=$(default_sslmode_for_host "$db_host" ''); fi
}

# Backs up, before anything is switched, the database the settings name, or every one of theirs with dbfilter. A run that
# found no settings may still be given a database with data, of another computer or of settings that were lost: such ones too.
backup_databases() {
  # db_host and the others are read by the functions this one calls.
  local db_host db_port db_user db_pass db_ssl db_name db_filter pg_dump db
  DATABASES=()
  read_backup_connection
  if [[ -z $db_user || ( -z $db_name && -z $db_filter ) ]]; then
    warn 'The settings name no PostgreSQL database; no backup was taken.'
    return 0
  fi
  validate_plain_database_name "$db_user" 'The Strata PostgreSQL user'
  if [[ -n $db_name ]]; then validate_plain_database_name "$db_name" 'db_name'; fi
  find_psql
  if [[ -z $db_filter ]]; then
    DATABASES=("$db_name")
  else
    list_owned_databases
  fi
  if (( ! EXISTING_CONFIG )); then keep_databases_with_data; fi
  if (( ${#DATABASES[@]} == 0 )); then
    DATABASE_WAS_EMPTY=1
    add_change 'Took no backup: the database holds nothing yet'
    return 0
  fi
  pg_dump=$(command -v pg_dump || true)
  if [[ -z $pg_dump ]]; then
    die 'pg_dump is needed to back up the database before this version of Strata starts with it. Install postgresql-client and rerun.'
  fi
  ensure_backup_folder
  for db in "${DATABASES[@]}"; do
    backup_one_database "$db"
  done
}

# Stops before anything is changed when the tools for the database are missing. With a new server they come along.
assert_postgres_tools() {
  local tool
  if (( PG_INSTALL || ! (DO_POSTGRES || MAKE_RESTORE_USER || DO_SERVICE || (EXISTING_CONFIG && DO_STRATA)) )); then return 0; fi
  for tool in psql pg_dump; do
    if ! command -v "$tool" >/dev/null 2>&1; then
      die "$tool is needed to set up the database, or to look whether it holds data and back it up. Install postgresql-client and rerun."
    fi
  done
}

# Refuses an answer to --allow-firewall-from that is no address, no network and not "any".
validate_firewall_source() {
  local source=$1 address bits='' part LC_ALL=C
  if [[ $source == any ]]; then return 0; fi
  address=${source%%/*}
  if [[ $source == */* ]]; then bits=${source#*/}; fi
  if [[ $source == */* && ! $bits =~ ^[0-9]{1,3}$ ]]; then address=''; fi
  if [[ $address =~ ^([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})$ ]]; then
    for part in "${BASH_REMATCH[@]:1}"; do if (( 10#$part > 255 )); then address=''; fi; done
    if [[ -n $address ]] && (( 10#${bits:-0} <= 32 )); then return 0; fi
  elif [[ $address =~ ^[0-9A-Fa-f:]*:[0-9A-Fa-f:]*:[0-9A-Fa-f:.]*$ ]] && (( 10#${bits:-0} <= 128 )); then
    return 0
  fi
  die "--allow-firewall-from takes any, an address or a network such as 10.0.0.0/8, not $(printf '%q' "$source")."
}

# Whether ufw is there and switched on.
ufw_is_active() {
  local status
  command -v ufw >/dev/null 2>&1 || return 1
  status=$(LC_ALL=C ufw status 2>/dev/null) || return 1
  [[ ${status%%$'\n'*} == 'Status: active' ]]
}

# The ports Strata answers other computers on, one on each line.
listening_ports() {
  local port
  port=$(effective_setting http_port '')
  printf '%s\n' "${port:-8700}"
  if [[ -n $(effective_setting acme_directory '') ]]; then printf '%s\n' "$(existing_value acme_http_port 80)"; fi
}

# Lets those named by --allow-firewall-from through ufw, and nobody when it was not given.
allow_through_firewall() {
  local source port interface
  interface=$(effective_setting http_interface '')
  if (( ${#FIREWALL_SOURCES[@]} > 0 )) && is_loopback_address "${interface:-127.0.0.1}"; then
    warn 'Strata answers only this computer (http_interface), so no firewall rule was made.'
    return 0
  fi
  for source in ${FIREWALL_SOURCES[@]+"${FIREWALL_SOURCES[@]}"}; do
    while IFS= read -r port; do
      ufw allow proto tcp from "$source" to any port "$port" comment 'Strata Server' >/dev/null || die "ufw refused the rule for $source to port $port. Strata itself is installed."
      add_change "ufw lets $source reach Strata on port $port"
    done < <(listening_ports)
  done
}

# Says plainly which port can be reached from where. Changes nothing.
show_network_reach() {
  local interface ports port
  interface=$(effective_setting http_interface '')
  interface=${interface:-127.0.0.1}
  ports=$(listening_ports | paste -sd, -)
  if is_loopback_address "$interface"; then
    printf '\nReachable from: this computer only. Strata answers on %s, port %s.\n' "$interface" "$ports"
    return 0
  fi
  printf '\nStrata answers other computers on %s, port %s.\n' "$interface" "$ports"
  if ufw_is_active; then
    printf 'ufw is on. Its rules that name the port (none below: others are refused, unless ufw lets everything in by default):\n'
    while IFS= read -r port; do
      LC_ALL=C ufw status | grep -E "(^|[^0-9])$port([^0-9]|$)" || true
    done < <(listening_ports)
  else
    printf 'ufw is not on, so nothing this installer knows of stands in front: take port %s as reachable from EVERY computer that reaches this one.\n' "$ports"
  fi
  printf 'Rules made with other tools (nftables, iptables, a cloud provider) are not looked at.\n'
  if (( ${#FIREWALL_SOURCES[@]} == 0 )); then
    printf 'This installer changed no firewall rule. With ufw on, --allow-firewall-from 10.0.0.0/8 (or an address, or any) lets others in.\n'
  fi
}

# Fills NEWCFG with the present settings when no answers were asked for.
take_present_settings() {
  local key
  for key in "${CONFIG_KEYS[@]}"; do NEWCFG[$key]=${EXISTING[$key]-}; done
  NEWCFG[data_dir]=${NEWCFG[data_dir]:-$STATE_ROOT/data}
  NEWCFG[secrets_dir]=${NEWCFG[secrets_dir]:-$STATE_ROOT/secrets}
}

# Sets the folders of the service and prepares its settings, or gives those of an earlier run without a service their access.
prepare_folders_and_settings() {
  local key
  if (( ! CONFIG_DIRTY )) && (( ! EXISTING_CONFIG || ! (DO_SERVICE || EXISTING_SERVICE) )); then return 0; fi
  if (( ! CFG_BUILT )); then take_present_settings; fi
  for key in data_dir files_dir secrets_dir; do validate_safe_state_folder "${NEWCFG[$key]}" "$key"; done
  validate_distinct_state_folders
  initialize_state_folders
  if (( CONFIG_DIRTY )); then
    new_prepared_configuration
  else
    protect_config_file "$CONFIG_PATH"
    add_change 'Refreshed folder and configuration access for the service account'
  fi
}

# Puts the unit in place, runs the upgrade that was asked for, and starts the service when decide_service_start said so.
switch_service() {
  local own_address own_port
  assert_program_root_only
  # A run before this one may have sealed the master password as root, there being no account yet.
  if (( ! EXISTING_SERVICE )); then assert_data_of_service; fi
  register_strata_service
  if (( SERVICE_SHOULD_RUN )); then assert_port_free; fi # before the upgrade, after which the old version could not come back
  invoke_explicit_upgrade
  set_administrator_password
  if (( ! SERVICE_SHOULD_RUN )); then
    add_change "Left systemd unit $SERVICE_NAME stopped, as it was before this run"
  else
    start_strata_service
    add_change "Started systemd unit $SERVICE_NAME"
  fi
  # Only now, so that a computer that starts in the middle of a run does not start a version that was never seen running.
  if (( SERVICE_SHOULD_ENABLE )); then systemctl enable "$SERVICE_NAME"; fi
}

# Leaves word for the run after this one, should this one not finish, by a failure or a power cut: that Strata is to serve, so
# that nobody switched it off on purpose; or that a new version may have changed the database.
leave_mark() {
  if [[ ! -d $STATE_ROOT ]]; then
    install -d -m 0750 -o root -g "$SERVICE_GROUP" -- "$STATE_ROOT"
    add_change "Created folder $STATE_ROOT"
  fi
  : > "$STATE_ROOT/$1"
}

# Lets the service's account read a program an earlier run copied before there was that account.
open_program_to_service() {
  local found
  validate_root_only_ancestors "$PROGRAM_DIR" 'The program folder'
  found=$(find "$PROGRAM_DIR" \( ! -uid 0 -o ! -type l -perm /022 \) -print -quit) || die "Could not look through $PROGRAM_DIR."
  if [[ -n $found ]]; then die "Only root may be able to change what Strata runs, and others can change this: $found"; fi
  ensure_plain_directory "$PROGRAM_PARENT" root "$SERVICE_GROUP" 0750
  chgrp -Rh "$SERVICE_GROUP" -- "$PROGRAM_DIR"
  chmod -R g+rX,o= -- "$PROGRAM_DIR"
  add_change "Gave group $SERVICE_GROUP leave to read the program at $PROGRAM_DIR"
}

# Keeps the program before this one beside it, once the new one runs.
keep_previous_program() {
  local previous="$PROGRAM_DIR.previous"
  if (( ! PROGRAM_SWITCH || ! PROGRAM_HAD_OLD )) || [[ ! -d $PROGRAM_ROLLBACK ]]; then return 0; fi
  if [[ -d $previous ]]; then
    rm -rf -- "$previous"
    add_change "Removed older retained program copy $previous"
  fi
  mv -- "$PROGRAM_ROLLBACK" "$previous"
  add_change "Kept previous Strata program beside the active one at $previous"
}

invoke_apply_plan() {
  validate_plan_mount_folders
  TRANSACTION=1
  if (( DO_SERVICE || EXISTING_SERVICE )); then
    ensure_service_account
    assert_certificates_readable
  fi
  if (( DO_POSTGRES )); then invoke_postgres_step; fi
  if (( MAKE_RESTORE_USER )); then invoke_restore_user_step; fi
  if (( DO_REDIS )); then invoke_redis_step; fi
  if (( DO_STRATA )); then
    copy_release_to_staging
  elif (( HAS_SERVICE_ACCOUNT && EXISTING_PROGRAM )); then
    open_program_to_service
  fi
  if (( DO_SERVICE && SERVICE_SHOULD_RUN )); then leave_mark "$SERVING_MARK"; fi
  # Before its folders are set and the master password is sealed as its account, the service this run is about stops.
  if (( EXISTING_SERVICE && DO_SERVICE )); then
    stop_strata_service
    add_change "Stopped systemd unit $SERVICE_NAME for the update"
  fi
  prepare_folders_and_settings
  if (( DO_SERVICE || (EXISTING_CONFIG && DO_STRATA) )); then backup_databases; fi
  if (( DO_STRATA )); then switch_program_files; fi
  if (( CONFIG_DIRTY )); then switch_configuration; fi
  if (( DO_SERVICE )); then
    switch_service
  elif (( CONFIG_DIRTY )); then
    add_change 'Service was not started because step 5 was skipped'
  fi
  TRANSACTION=0
  COMMITTED=1
  remove_marks
  keep_previous_program
  allow_through_firewall
}

# ------------------------------ main ------------------------------

# Only programs of the system, whatever the caller's PATH names first.
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
export PATH

while (($#)); do
  case "$1" in
    --check|--dry-run) DRY_RUN=1 ;;
    --release-dir)
      if (($# < 2)); then die '--release-dir needs a folder.'; fi
      RELEASE_INPUT=$2
      shift
      ;;
    --release-dir=*) RELEASE_INPUT=${1#*=} ;;
    --allow-firewall-from)
      if (($# < 2)); then die '--allow-firewall-from needs any, an address or a network.'; fi
      validate_firewall_source "$2"
      FIREWALL_SOURCES+=("$2")
      shift
      ;;
    --allow-firewall-from=*)
      validate_firewall_source "${1#*=}"
      FIREWALL_SOURCES+=("${1#*=}")
      ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; die "Unknown argument: $1" ;;
  esac
  shift
done

# The folder this was started in may be anybody's; nothing is looked for in it from here on.
if [[ -n $RELEASE_INPUT && $RELEASE_INPUT != /* ]]; then RELEASE_INPUT=$PWD/$RELEASE_INPUT; fi
cd /

if (( DRY_RUN )); then
  show_dry_run
  exit 0
fi

trap on_error ERR
trap 'finish_failure 130 "interrupted (INT)."' INT
trap 'finish_failure 143 "terminated (TERM)."' TERM
trap 'finish_failure 129 "hangup (HUP)."' HUP
trap cleanup_scratch EXIT

if [[ $(uname -s) != Linux ]]; then die 'This installer supports Linux only.'; fi
if (( EUID != 0 )); then die 'Run this installer as root (for example with sudo).'; fi
if [[ ! -r /etc/os-release ]]; then die 'Cannot read /etc/os-release; this version supports Debian and Ubuntu only.'; fi
# shellcheck disable=SC1091
. /etc/os-release
if [[ ${ID:-} != debian && ${ID:-} != ubuntu ]]; then
  die "This first version supports Debian and Ubuntu with apt/systemd only (found ID=${ID:-unknown}). See installer/README.md for how other distributions differ."
fi
if ! command -v apt-get >/dev/null 2>&1 || ! command -v systemctl >/dev/null 2>&1; then
  die 'This first version needs apt-get and systemd.'
fi
if (( ${#FIREWALL_SOURCES[@]} > 0 )) && ! ufw_is_active; then
  die '--allow-firewall-from needs ufw, switched on: there is no other firewall this installer can set. Nothing was changed.'
fi
assert_scram_self_check

find_existing_installation
UPDATE=0
if (( EXISTING_CONFIG || EXISTING_PROGRAM || EXISTING_SERVICE )); then UPDATE=1; fi
printf 'Strata installer for Linux (Debian/Ubuntu)\n'
case "$RUN_KIND" in
  update) printf 'Existing installation found. Answers are offered again; existing files are only replaced after confirmation.\n' ;;
  again) printf 'An earlier run did not finish. The account, folders, database and Redis it made are used again: give the same PostgreSQL password as then.\n' ;;
  first) printf 'First installation on this computer.\n' ;;
esac
printf '\n'

printf 'Step 1 - PostgreSQL (optional)\n'
default_do=0
if (( ! UPDATE )); then default_do=1; fi
ask_yes_no 'Set up PostgreSQL now (install or provision role/database)?' "$default_do"
DO_POSTGRES=$ANSWER
if (( DO_POSTGRES )); then read_postgres_step; fi

printf '\nStep 2 - Redis (optional)\n'
ask_yes_no 'Set up or change shared Redis settings?' 0
DO_REDIS=$ANSWER
if (( DO_REDIS )); then read_redis_step; fi

printf '\nStep 3 - Strata program\n'
default_do=0
if new_program_is_due; then default_do=1; fi
ask_yes_no 'Copy/replace Strata program files now?' "$default_do"
DO_STRATA=$ANSWER
if (( DO_STRATA )); then
  source_dir=$RELEASE_INPUT
  if [[ -z $source_dir ]]; then
    ask_text 'Built release folder (full path; contains strata, apps, client and strata.sha256)' '' 0 0 1
    source_dir=$REPLY_VALUE
  fi
  check_release "$source_dir"
fi

printf '\nStep 4 - Configuration\n'
read_configuration_choice
read_restore_user_step
if (( DO_STRATA )); then plan_allowed_apps; fi

if (( UPDATE && DO_STRATA && ! DO_CONFIG )); then
  expected_client="$PROGRAM_DIR/$RELEASE_CLIENT_REL"
  existing_client=$(existing_value client_dir '')
  existing_client=${existing_client%/}
  expected_client=${expected_client%/}
  if [[ -n $existing_client && $existing_client != "$expected_client" ]]; then
    die "The new release's client folder is $expected_client, but the existing configuration names $existing_client. Rerun and choose to review configuration answers."
  fi
fi

runtime_change=0
if (( DO_STRATA || CONFIG_DIRTY )); then runtime_change=1; fi
printf '\nStep 5 - Service\n'
ask_yes_no 'Register and start/restart the Strata service now?' 1
DO_SERVICE=$ANSWER
if (( DO_SERVICE )); then decide_service_start; fi
if (( UPDATE && EXISTING_SERVICE && DO_SERVICE == 0 && (runtime_change || DO_POSTGRES || DO_REDIS) )); then
  printf 'The service must be stopped to apply the answers above, so nothing was changed.\n'
  exit 0
fi
if (( DO_SERVICE )); then
  have_program=0
  have_config=0
  if (( DO_STRATA || EXISTING_PROGRAM )); then have_program=1; fi
  if (( CONFIG_DIRTY || EXISTING_CONFIG )); then have_config=1; fi
  if (( have_program == 0 || have_config == 0 )); then
    die 'The service needs both the Strata program and a configuration. Enable those steps, or skip the service.'
  fi
fi
if (( (runtime_change || DO_POSTGRES || DO_REDIS || DO_SERVICE) == 0 )); then
  printf 'No changes requested.\n'
  exit 0
fi
if (( CONFIG_DIRTY && CHANGE_ADMIN )); then
  if (( ! DO_STRATA )) && [[ ! -x "$PROGRAM_DIR/strata" ]]; then
    die 'Strata executable is needed to seal the master password. Enable the program step (or install a program) and rerun.'
  fi
fi
assert_postgres_tools

UPGRADE_APPS=''
many_databases=0
if (( EXISTING_CONFIG )) && [[ -n $(existing_value dbfilter '') ]]; then many_databases=1; fi
if (( DB_ANSWERED )); then
  if [[ -n $DB_FILTER ]]; then many_databases=1; else many_databases=0; fi
fi
if (( CFG_BUILT )); then
  if [[ -n ${NEWCFG[dbfilter]} ]]; then many_databases=1; else many_databases=0; fi
fi
if (( UPDATE && DO_SERVICE && many_databases == 0 && ! PROGRAM_MAY_BE_OLDER )); then
  ask_text 'Apps whose data files to reload explicitly with --upgrade (comma-separated; blank = normal version migrations only)' '' 1 0 0
  UPGRADE_APPS=$REPLY_VALUE
  if [[ -n $UPGRADE_APPS && ! $UPGRADE_APPS =~ ^[a-z_][a-z0-9_]*(,[a-z_][a-z0-9_]*)*$ ]]; then
    die 'Upgrade app names must be lower-case names separated by commas.'
  fi
fi

if (( DO_SERVICE )); then read_administrator_password; fi

show_confirmed_plan
invoke_apply_plan
print_changes
if (( DO_SERVICE || EXISTING_SERVICE )); then
  show_network_reach
  show_first_login
fi
exit 0
