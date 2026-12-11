#!/bin/bash
# Installs vimp-autoupdate on a Wings node (as root, from a checkout of this repository):
#   sudo bash packaging/pterodactyl/install-autoupdate.sh
# Run it again after pulling a newer start.sh or vimp-autoupdate.sh. Logs: journalctl -u vimp-autoupdate
set -e
here=$(cd "$(dirname "$0")" && pwd)
install -D -m 755 "$here/vimp-autoupdate.sh" /usr/local/sbin/vimp-autoupdate
install -D -m 644 "$here/start.sh" /usr/local/lib/vimp-autoupdate/start.sh
install -m 644 "$here/vimp-autoupdate.service" "$here/vimp-autoupdate.timer" /etc/systemd/system/
if [ ! -f /etc/default/vimp-autoupdate ]; then
    cat > /etc/default/vimp-autoupdate << 'CONF'
# vimp-autoupdate settings (see /usr/local/sbin/vimp-autoupdate). Uncomment to change.
#VIMP_WARN_SECS=120
#VIMP_SAY_SOON="[VI:MP] The server updates to %s in %d seconds."
#VIMP_SAY_NOW="[VI:MP] The server is updating now: join again in a minute."
#VIMP_EGG_NAME=VI:MP
#VIMP_PANEL_DB=panel
CONF
fi
systemctl daemon-reload
systemctl enable --now vimp-autoupdate.timer
echo "vimp-autoupdate installed: $(systemctl is-active vimp-autoupdate.timer); dry run: VIMP_DRY_RUN=1 vimp-autoupdate"
