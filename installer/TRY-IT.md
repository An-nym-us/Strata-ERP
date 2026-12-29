# Trying the installer on a virtual machine

For a first real run on a machine you throw away. Take a snapshot before step 3, so that you can go back and do it again.
What the installer does and why stands in [README.md](README.md).

You need the lane or branch built, with the list of allowed apps in it (`strata config x.conf` writes a file that names `apps_allowed`).

## Windows 11

**1. Make the release,** on the computer that builds Strata (`npm ci` comes before the build: apps with an editor of their own are built with the client's packages):

```powershell
cd client; npm ci; npm run build; cd ..
node tools\release.mjs <build folder> C:\Temp\strata-release
```

You should see `strata-release: <n> files, listed in strata.sha256`.

**2. Bring it into the machine:** a fresh Windows 11 with nothing installed. Copy `strata-release` and the `installer` folder into it, say to the public folder (`$env:PUBLIC`). Open **Windows PowerShell** with *Run as administrator*:

```powershell
Copy-Item "$env:PUBLIC\strata-release" "$env:ProgramFiles\Strata-release" -Recurse
Copy-Item "$env:PUBLIC\installer" "$env:ProgramFiles\Strata-installer" -Recurse
cd "$env:ProgramFiles\Strata-installer"
```

**PostgreSQL:** either install version 17.12 or 18.7 yourself from postgresql.org first and answer "use an existing server"; or download EDB's installer, compare `Get-FileHash` with a second download on another connection, and write its name and hash into the table at the top of `install.ps1`. Without that the installer refuses it, as it should.

**3. Look first, then run:**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1 -Check -ReleaseDir "$env:ProgramFiles\Strata-release"
powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1 -ReleaseDir "$env:ProgramFiles\Strata-release"
```

The first says that nothing is installed yet and that the release has everything it needs. The second asks; Enter takes the default except for the passwords. One of them is that of Strata's administrator: note it, you log in with it. At the end it lists its changes, and says "this computer only" and "Log in as admin with the password you gave".

**4. See that it works:**

| Try | You should see |
| --- | --- |
| Open `http://localhost:8700` | Strata's log-on page |
| Log in as `admin` with the password you gave | Strata's home screen |
| Log in as `admin` with the password `admin` | Refused |
| `Get-ScheduledTask 'Strata Server'` | `Running` |
| `(Get-Process strata -IncludeUserName).UserName` | `<computer>\StrataSvc` |
| Restart the machine, wait a minute, open the page | It is there without anybody logging on |
| Log on to Windows as a normal user and open `C:\ProgramData\Strata\strata.conf` | Access is denied |

When you gave no password, or it is lost, set one in the administrator's window: `& "$env:ProgramFiles\Strata\program\strata.exe" passwd admin -c C:\ProgramData\Strata\strata.conf`.

**5. Run it again:** the same command. It must say that an installation was found, take a backup, replace the program and start again. The page works, what you entered is still there, and `C:\ProgramData\Strata\backups` holds a `.dump` file.

**6. Let it fail once:** go back to the snapshot, and answer 135 as the HTTP port (Windows itself has it). It must say that another program has that port, remove the task and keep the account. Run it again with 8700: it must work.

**7. Many databases:** go back to the snapshot, and answer yes to serving many databases and to the database manager. Then:

| Try | You should see |
| --- | --- |
| The list of changes at the end | `Created PostgreSQL role strata_restore` and the bound on its temporary files; its password nowhere |
| `Select-String restore C:\ProgramData\Strata\strata.conf` as administrator | `db_restore_user` and `db_restore_password`; as a normal user access is denied |
| In the database manager: make a database, back it up, bring it back under another name | The other name in the list, with the same data |
| Run the installer again | It does not ask for PostgreSQL's administrator, and `C:\ProgramData\Strata\backups` has a `strata-strata_manager_strata-….dump` too |
| As administrator delete the two `db_restore_` lines, and run it again | It asks whether to make that user; yes and the administrator's password: `Took over PostgreSQL role strata_restore` |

**8. Take it off** (as administrator). This removes the program and the service. The database, files, settings, key and backups stay:

```powershell
Stop-ScheduledTask 'Strata Server'; Unregister-ScheduledTask 'Strata Server' -Confirm:$false
Remove-LocalUser StrataSvc
Remove-NetFirewallRule -Name 'Strata-Server-In' -ErrorAction SilentlyContinue
Remove-Item "$env:ProgramFiles\Strata", "$env:ProgramFiles\Strata-release", "$env:ProgramFiles\Strata-installer" -Recurse -Force
```

### This deletes everything people entered

Files, settings, the key and **the backups** in `C:\ProgramData\Strata\backups` too: copy those elsewhere first if anybody may want them. The newest is as old as the last update. The service's own folders are closed even to administrators, so each is opened first; a link in one is not followed.

```powershell
function Remove-ServiceFolder($Path) {
    takeown /F $Path | Out-Null
    icacls $Path /grant "$env:USERDOMAIN\${env:USERNAME}:(OI)(CI)F" /Q | Out-Null
    foreach ($Folder in Get-ChildItem -LiteralPath $Path -Directory -Force) {
        if (-not ($Folder.Attributes -band [IO.FileAttributes]::ReparsePoint)) { Remove-ServiceFolder $Folder.FullName }
    }
    cmd /c rd /s /q "$Path"
}
Remove-ServiceFolder C:\ProgramData\Strata
```

PostgreSQL, with its users `strata` and `strata_restore`, goes through *Settings, Apps*; it leaves its `data` folder with the database, which you delete. The log-on rules of the removed account stay in `secpol.msc` as a bare number (`S-1-5-21-…`) and do nothing.

## Ubuntu 26.04 or Debian 13

**1. Make the release** on the same release of the same distribution (for Ubuntu 26.04 the Ubuntu on the building computer will do):

```bash
(cd client && npm ci && npm run build)
cmake -S . -B ~/build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build ~/build
node tools/release.mjs ~/build ~/strata-release
```

**2. Bring it into the machine** with the `installer` folder, then:

```bash
sudo cp -r strata-release /opt/strata-release
sudo cp -r installer /opt/strata-installer
```

**3. Look first, then run:**

```bash
sudo bash /opt/strata-installer/install.sh --check --release-dir /opt/strata-release
sudo bash /opt/strata-installer/install.sh --release-dir /opt/strata-release
```

On a fresh machine the first says it would ask to install `libpq5` (and perhaps `libicu78`), the second asks that at step 3. Answer yes to installing PostgreSQL. One of the passwords it asks for is that of Strata's administrator: note it, you log in with it. At the end it lists its changes, and says "this computer only" and "Log in as admin with the password you gave".

**4. See that it works:**

| Try | You should see |
| --- | --- |
| `curl -s http://localhost:8700` | The start of a web page (`<!doctype html>`) |
| `systemctl status strata` | `active (running)`, and `enabled` |
| `ps -o user= -C strata` | `strata` |
| `cat /etc/strata/strata.conf` as a normal user | Permission denied |
| `sudo reboot`, then `curl` again | The same answer |

From another computer, open an SSH tunnel to see the page: `ssh -L 8700:localhost:8700 <machine>`. Log in there as `admin` with the password you gave; the password `admin` must be refused.

When you gave none, or it is lost: `sudo -u strata /opt/strata/program/strata passwd admin -c /etc/strata/strata.conf`.

**5. Run it again:** the same command. It must find the installation, take a backup into `/var/backups/strata`, and start again with your data.

**6. Let it fail once:** go back to the snapshot, run `python3 -m http.server 8700` in a second window, and install. It must say that another program has that port, remove the unit and keep the account `strata`. Stop the other program and run it again **with the same database password**: it must work.

**7. Many databases:** go back to the snapshot, and answer yes to serving many databases and to the database manager. Then:

| Try | You should see |
| --- | --- |
| The list of changes at the end | `Created PostgreSQL role strata_restore` and the bound on its temporary files; its password nowhere |
| `sudo grep restore /etc/strata/strata.conf` | `db_restore_user` and `db_restore_password`; without `sudo` permission is denied |
| `sudo -u postgres psql -c '\drds strata_restore'` | `temp_file_limit`, a quarter of what `df` shows free or `51200MB`, and `log_min_messages=fatal` |
| In the database manager: make a database, back it up, bring it back under another name | The other name in the list, with the same data |
| Run the installer again | It says nothing of that user, and `/var/backups/strata` has a `strata-strata_manager_strata-….dump` too |
| `sudo sed -i '/^db_restore_/d' /etc/strata/strata.conf`, and run it again | It asks whether to make that user, and no password: `Took over PostgreSQL role strata_restore` |

**8. Take it off.** This removes the program and the service. The database, files, settings, key and backups stay:

```bash
sudo systemctl disable --now strata; sudo rm /etc/systemd/system/strata.service; sudo systemctl daemon-reload
sudo rm -rf /opt/strata /opt/strata-release /opt/strata-installer
```

### This deletes everything people entered

The first line deletes the database (with many, `dropdb` each that `sudo -u postgres psql -l` shows as owned by `strata`, first), the second the files, the key and the settings. The third deletes **the backups**: copy them elsewhere first if anybody may want them. The newest is as old as the last update.

```bash
sudo -u postgres dropdb strata; sudo -u postgres dropuser --if-exists strata_restore; sudo -u postgres dropuser strata
sudo rm -rf /var/lib/strata /etc/strata; sudo userdel strata
sudo rm -rf /var/backups/strata
```

## If something goes wrong

Copy the whole window, from the first question to the last line: no password is ever shown in it. On Linux add `journalctl -u strata -n 100`.
