#!/usr/bin/env bash
# blobby-setup.sh: installs a Blobby Volley 2 server as a locked-down systemd service.
#
#   sudo bash blobby-setup.sh install --domain games.example.eu [--name "My server"] [--port 1234] [--max 20]
#   sudo bash blobby-setup.sh status
#   sudo bash blobby-setup.sh stop | start        # close/open the game while nobody plays
#   sudo bash blobby-setup.sh uninstall
#   sudo bash blobby-setup.sh bot-install --file blobby-bot.tar.gz [--bot-level easy|normal|hard] [--bot-name CPU]
#   sudo bash blobby-setup.sh bot-uninstall
#   sudo bash blobby-setup.sh teams-install --file blobby-server-teams.tar.gz   # team server (1 vs 1 unchanged)
#   (bot-install and teams-install also take --url URL --sha256 HASH instead of --file)
#   sudo bash blobby-setup.sh teams-uninstall     # back to Ubuntu's blobby-server
#
# What "install" changes on the machine (and nothing else):
#   - apt installs the Ubuntu package blobby-server (+ blobby-data)
#   - writes /usr/share/blobby/server/hosted.xml (server name, port, player limit)
#   - writes /etc/systemd/system/blobby.service and starts it
#   - if ufw is ON, adds one rule: allow <port>/udp. Other firewalls are only reported, never edited.
# It doesn't touch Docker, your other services, users, SSH, or any secrets.
# The server runs as a throwaway system user with no home, no write access, and no privileges.
#
# What "bot-install" changes: takes the CPU player package (--file, or --url checked against --sha256),
# puts it in /opt/blobby-bot, writes /etc/systemd/system/blobby-bot.service and starts it.
# The bot connects to the local server, keeps one open game in the lobby, plays whoever joins,
# and runs as a throwaway user like the server. It needs no open ports of its own.
#
# What "teams-install" changes: takes the team server package (--file, or --url checked against --sha256)
# to /opt/blobby-teams, points ExecStart of blobby.service at it and restarts the service.
# Same port, same hosted.xml, same lock-down. Old 1 vs 1 clients keep working on it.

set -euo pipefail
CMD="${1:-}"; [ $# -gt 0 ] && shift
PKG_FILE=""; PKG_URL=""; PKG_SHA256=""
PORT=1234; MAX=20; NAME="Blobby Volley 2"; DOMAIN=""; BOT_LEVEL=normal; BOT_NAME="CPU"
while [ $# -gt 0 ]; do
  case "$1" in
    --port)   PORT="${2:?}"; shift ;;
    --max)    MAX="${2:?}"; shift ;;
    --name)   NAME="${2:?}"; shift ;;
    --domain) DOMAIN="${2:?}"; shift ;;
    --bot-level) BOT_LEVEL="${2:?}"; shift ;;
    --bot-name)  BOT_NAME="${2:?}"; shift ;;
    --file)   PKG_FILE="${2:?}"; shift ;;
    --url)    PKG_URL="${2:?}"; shift ;;
    --sha256) PKG_SHA256="${2:?}"; shift ;;
    *) echo "unknown option: $1"; exit 1 ;;
  esac
  shift
done

UNIT=/etc/systemd/system/blobby.service
BOT_UNIT=/etc/systemd/system/blobby-bot.service
BOT_DIR=/opt/blobby-bot
TEAMS_DIR=/opt/blobby-teams
CONF_DIR=/usr/share/blobby/server
CONF="$CONF_DIR/hosted.xml"
BIN=/usr/games/blobby-server

say()  { printf '\033[1m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[33m !\033[0m  %s\n' "$*"; }
die()  { printf '\033[31m x\033[0m  %s\n' "$*"; exit 1; }
get_pkg() { # copies --file, or downloads --url and checks --sha256, to $1
  if [ -n "$PKG_FILE" ]; then
    [ -f "$PKG_FILE" ] || die "no such file: $PKG_FILE"; cp "$PKG_FILE" "$1"
  elif [ -n "$PKG_URL" ]; then
    [ -n "$PKG_SHA256" ] || die "--url needs --sha256"
    curl -fsSL "$PKG_URL" -o "$1" || die "download failed: $PKG_URL"
    echo "$PKG_SHA256  $1" | sha256sum -c --quiet - || die "checksum mismatch, not installing"
  else
    die "give the package: --file PATH, or --url URL --sha256 HASH"
  fi
}
listening() { ss -Hlun 2>/dev/null | awk '{print $4}' | grep -q ":$PORT\$"; }

[ "$(id -u)" = 0 ] || die "run with sudo"
case "$PORT" in ''|*[!0-9]*) die "--port must be a number" ;; esac
case "$MAX"  in ''|*[!0-9]*) die "--max must be a number" ;; esac
[ "$PORT" -ge 1024 ] && [ "$PORT" -le 65535 ] || die "--port must be 1024-65535"
# keep the name to plain characters so it can't break the XML file
NAME=$(printf '%s' "$NAME" | tr -cd 'A-Za-z0-9 ._-' | cut -c1-40)
BOT_NAME=$(printf '%s' "$BOT_NAME" | tr -cd 'A-Za-z0-9 ._-' | cut -c1-16)
[ -n "$BOT_NAME" ] || BOT_NAME=CPU

case "$CMD" in
install)
  . /etc/os-release 2>/dev/null || true
  case "${ID:-}${ID_LIKE:-}" in *debian*|*ubuntu*) ;; *) die "this script is for Ubuntu/Debian" ;; esac

  if ss -Hlunp 2>/dev/null | awk '{print $4" "$6}' | grep ":$PORT " | grep -vq blobby; then
    die "UDP $PORT is already used by another program, pick another with --port"
  fi

  say "Installing blobby-server from Ubuntu's packages"
  apt-get update -qq
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq blobby-server >/dev/null
  [ -x "$BIN" ] || die "blobby-server not found at $BIN after install"
  VER=$(dpkg-query -W -f='${Version}' blobby-server)
  say "Installed blobby-server $VER"

  say "Writing server settings to $CONF"
  mkdir -p "$CONF_DIR"
  cat > "$CONF" <<XML
<?xml version="1.0" encoding="utf-8"?>
<userconfig>
	<var name="speeds" value="30 60 75 90 120"/>
	<var name="port" value="$PORT"/>
	<var name="maximum_clients" value="$MAX"/>
	<var name="name" value="$NAME"/>
	<var name="description" value="${DOMAIN:-Blobby Volley 2}"/>
	<var name="rules" value="default.lua classic.lua back_defence.lua one_hit_wonder.lua the_double.lua firewall.lua sticky_mode.lua jumping_jack.lua tennis.lua"/>
</userconfig>
XML
  chmod 644 "$CONF"

  say "Writing locked-down service $UNIT"
  cat > "$UNIT" <<UNITFILE
[Unit]
Description=Blobby Volley 2 server (UDP $PORT)
After=network-online.target
Wants=network-online.target

[Service]
ExecStart=$BIN --no-daemon --config-file hosted.xml
StandardInput=null
Restart=on-failure
RestartSec=5

# runs as a throwaway user that exists only while the service runs
DynamicUser=yes
Environment=HOME=/nonexistent
# can't read or write anything outside what it needs
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
# no privileges at all
NoNewPrivileges=yes
CapabilityBoundingSet=
AmbientCapabilities=
RestrictSUIDSGID=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictRealtime=yes
RestrictNamespaces=yes
SystemCallArchitectures=native
SystemCallFilter=@system-service
SystemCallFilter=~@privileged @resources
SystemCallErrorNumber=EPERM
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX
UMask=0077
# if someone floods it, it can't take the machine down with it
MemoryMax=256M
CPUQuota=60%
TasksMax=64

[Install]
WantedBy=multi-user.target
UNITFILE

  if command -v systemd-analyze >/dev/null; then
    systemd-analyze verify "$UNIT" 2>&1 | grep -v '^$' || true
  fi
  systemctl daemon-reload
  systemctl enable --now blobby.service >/dev/null 2>&1 || true
  systemctl restart blobby.service

  say "Waiting for the server to start"
  for _ in 1 2 3 4 5 6 7 8 9 10; do listening && break; sleep 1; done
  if listening; then
    say "Running: listening on UDP $PORT"
  else
    journalctl -u blobby.service -n 30 --no-pager || true
    die "the server didn't start, see the log above"
  fi

  # firewall on this machine
  if command -v ufw >/dev/null && ufw status 2>/dev/null | grep -q 'Status: active'; then
    ufw allow "$PORT/udp" comment 'Blobby Volley 2' >/dev/null && say "ufw: allowed $PORT/udp"
  fi
  if command -v nft >/dev/null && nft list ruleset 2>/dev/null | grep -q 'hook input.*policy drop'; then
    warn "nftables drops incoming traffic by default here. UDP $PORT needs an allow rule. Not changed by this script."
  fi

  # does the domain point here?
  if [ -n "$DOMAIN" ]; then
    D=$(getent ahostsv4 "$DOMAIN" 2>/dev/null | awk 'NR==1{print $1}')
    if [ -z "$D" ]; then
      warn "$DOMAIN doesn't resolve yet. Add an A record pointing to this server."
    elif ip -o addr show 2>/dev/null | grep -qw "$D"; then
      say "$DOMAIN points at this server"
    else
      warn "$DOMAIN points at a different machine (e.g. a website host). The server still runs fine; players need a name that points HERE, e.g. a subdomain with an A record to this server's IP."
    fi
  fi

  echo
  echo "Done. One step left, outside the server:"
  echo "  Hetzner Cloud console > Firewalls > (your firewall) > Inbound rules > Add rule:"
  echo "    Protocol UDP, Port $PORT, Source: Any IPv4 (and Any IPv6 if you like)"
  echo "  (If no firewall is attached to the server in the console, skip this.)"
  echo
  echo "Players: Blobby > Online Game > add server ${DOMAIN:-<your domain>}, port $PORT."
  echo "Their game version must match $VER (1.1.x)."
  echo "Close it when nobody plays:  sudo bash $0 stop    Open again:  sudo bash $0 start"
  ;;

status)
  systemctl --no-pager status blobby.service | head -12 || true
  if [ -f "$BOT_UNIT" ]; then
    echo; systemctl --no-pager status blobby-bot.service | head -6 || true
    echo "bot log:"; journalctl -u blobby-bot.service -n 5 --no-pager -o cat 2>/dev/null | grep 'bot:' || true
  fi
  listening && echo "listening on UDP $PORT" || echo "not listening on UDP $PORT"
  echo "recent log:"; journalctl -u blobby.service -n 10 --no-pager 2>/dev/null || true
  ;;

stop)  systemctl stop blobby.service;  say "stopped: nothing answers on UDP $PORT now" ;;
start) systemctl start blobby.service; say "started" ;;

uninstall)
  systemctl disable --now blobby-bot.service 2>/dev/null || true
  rm -f "$BOT_UNIT"; rm -rf "$BOT_DIR"
  systemctl disable --now blobby.service 2>/dev/null || true
  rm -f "$UNIT" "$CONF"; rmdir "$CONF_DIR" 2>/dev/null || true
  systemctl daemon-reload
  if command -v ufw >/dev/null && ufw status 2>/dev/null | grep -q "$PORT/udp"; then ufw delete allow "$PORT/udp" >/dev/null || true; fi
  say "Service and settings removed. To remove the program too: sudo apt remove blobby-server blobby-data"
  echo "Also delete the UDP $PORT rule in the Hetzner console."
  ;;

bot-install)
  [ -f "$UNIT" ] || die "install the server first: sudo bash $0 install"
  case "$BOT_LEVEL" in easy) STRENGTH=18 ;; normal) STRENGTH=8 ;; hard) STRENGTH=0 ;; *) die "--bot-level must be easy, normal or hard" ;; esac
  say "Installing libraries the bot needs (already there if the server is installed)"
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libsdl2-2.0-0 liblua5.3-0 libtinyxml2-10 libphysfs1 curl >/dev/null
  TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
  say "Getting the bot package"
  get_pkg "$TMP/bot.tgz"
  tar xzf "$TMP/bot.tgz" -C "$TMP"
  systemctl stop blobby-bot.service 2>/dev/null || true
  rm -rf "$BOT_DIR"; mv "$TMP/blobby-bot" "$BOT_DIR"
  chown -R root:root "$BOT_DIR"; chmod -R go-w "$BOT_DIR"
  sed -i "s#value=\"127.0.0.1:1234\"#value=\"127.0.0.1:$PORT\"#; s#name=\"left_player_name\" value=\"CPU\"#name=\"left_player_name\" value=\"$BOT_NAME\"#; s#name=\"network_bot_strength\" value=\"[0-9]*\"#name=\"network_bot_strength\" value=\"$STRENGTH\"#" "$BOT_DIR/data/config.xml"

  say "Writing locked-down service $BOT_UNIT"
  cat > "$BOT_UNIT" <<UNITFILE
[Unit]
Description=Blobby Volley 2 CPU player
After=blobby.service
BindsTo=blobby.service

[Service]
WorkingDirectory=$BOT_DIR
ExecStart=$BOT_DIR/blobby-bot
StandardInput=null
Restart=always
RestartSec=5
Environment=SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy HOME=/var/lib/blobby-bot
DynamicUser=yes
StateDirectory=blobby-bot
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectKernelLogs=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
ProtectProc=invisible
NoNewPrivileges=yes
CapabilityBoundingSet=
AmbientCapabilities=
RestrictSUIDSGID=yes
LockPersonality=yes
MemoryDenyWriteExecute=yes
RestrictRealtime=yes
RestrictNamespaces=yes
SystemCallArchitectures=native
SystemCallFilter=@system-service
SystemCallFilter=~@privileged @resources
SystemCallErrorNumber=EPERM
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX
UMask=0077
MemoryMax=128M
CPUQuota=40%
TasksMax=32

[Install]
WantedBy=blobby.service
UNITFILE
  systemctl daemon-reload
  systemctl enable --now blobby-bot.service >/dev/null 2>&1 || true
  systemctl restart blobby-bot.service
  sleep 6
  if systemctl is-active --quiet blobby-bot.service; then
    say "Bot running as '$BOT_NAME' ($BOT_LEVEL). It opens a game in the lobby; join it from Online Game."
  else
    journalctl -u blobby-bot.service -n 30 --no-pager || true
    die "the bot didn't start, see the log above"
  fi
  ;;

bot-uninstall)
  systemctl disable --now blobby-bot.service 2>/dev/null || true
  rm -f "$BOT_UNIT"; rm -rf "$BOT_DIR"
  systemctl daemon-reload
  say "Bot removed"
  ;;

teams-install)
  [ -f "$UNIT" ] || die "install the server first: sudo bash $0 install"
  say "Installing libraries the server build needs"
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libsdl2-2.0-0 liblua5.3-0 libtinyxml2-10 libphysfs1 curl >/dev/null
  TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
  say "Getting the team server package"
  get_pkg "$TMP/s.tgz"
  tar xzf "$TMP/s.tgz" -C "$TMP"
  if ldd "$TMP/blobby-teams/blobby-server" | grep -q "not found"; then
    ldd "$TMP/blobby-teams/blobby-server" | grep "not found"; die "libraries missing for the server build, nothing changed"
  fi
  rm -rf "$TEAMS_DIR"; mv "$TMP/blobby-teams" "$TEAMS_DIR"
  ln -sfn /usr/share/blobby "$TEAMS_DIR/data"   # game data and hosted.xml from the Ubuntu package
  chown -R root:root "$TEAMS_DIR"; chmod -R go-w "$TEAMS_DIR"
  sed -i "s#^ExecStart=.*#ExecStart=$TEAMS_DIR/blobby-server --no-daemon --config-file hosted.xml#" "$UNIT"
  grep -q '^WorkingDirectory=' "$UNIT" || sed -i "s#^ExecStart=#WorkingDirectory=$TEAMS_DIR\nExecStart=#" "$UNIT"
  systemctl daemon-reload
  systemctl restart blobby.service
  for _ in 1 2 3 4 5 6 7 8 9 10; do listening && break; sleep 1; done
  if listening; then
    systemctl is-enabled --quiet blobby-bot.service 2>/dev/null && systemctl restart blobby-bot.service
    say "Running the team server build on UDP $PORT. Undo with: sudo bash $0 teams-uninstall"
  else
    journalctl -u blobby.service -n 30 --no-pager || true
    warn "the server build didn't start, going back to Ubuntu's blobby-server"
    sed -i "s#^ExecStart=.*#ExecStart=$BIN --no-daemon --config-file hosted.xml#; /^WorkingDirectory=/d" "$UNIT"
    systemctl daemon-reload; systemctl restart blobby.service
    exit 1
  fi
  ;;

teams-uninstall)
  [ -f "$UNIT" ] || die "no server installed"
  sed -i "s#^ExecStart=.*#ExecStart=$BIN --no-daemon --config-file hosted.xml#; /^WorkingDirectory=/d" "$UNIT"
  systemctl daemon-reload
  systemctl restart blobby.service
  rm -rf "$TEAMS_DIR"
  systemctl is-enabled --quiet blobby-bot.service 2>/dev/null && systemctl restart blobby-bot.service
  say "Back on Ubuntu's blobby-server"
  ;;

*) sed -n '2,11p' "$0"; exit 1 ;;
esac
