#!/bin/sh
# Deploys the kiln dashboard to the Home Assistant host (the nuc). Run in
# Git Bash, from any folder:
#
#   sh deploy.sh            # copy the card and dashboard
#   sh deploy.sh restart    # also restart Home Assistant regardless
#
# Home Assistant tells browsers to cache /local files for a month, so the card
# is loaded as kiln-card.js?v=<hash of the file>. When the card changes, this
# script updates that version in configuration.yaml and restarts Home
# Assistant so browsers fetch the new copy.
#
# The first deploy also needs the configuration.yaml additions in
# config-additions.yaml; see README.md.
set -e
cd "$(dirname "$0")"
HOST=elabuschagne@192.168.2.58
VERSION=$(md5sum www/kiln/kiln-card.js | cut -c1-8)

scp -q www/kiln/kiln-card.js dashboards/kiln.yaml "$HOST":/tmp/
CHANGED=$(ssh "$HOST" "
set -e
docker exec homeassistant mkdir -p /config/www/kiln /config/dashboards
docker cp /tmp/kiln-card.js homeassistant:/config/www/kiln/kiln-card.js
docker cp /tmp/kiln.yaml homeassistant:/config/dashboards/kiln.yaml
rm /tmp/kiln-card.js /tmp/kiln.yaml
if docker exec homeassistant grep -q 'kiln-card.js?v=$VERSION' /config/configuration.yaml; then
  echo no
else
  docker exec homeassistant sed -i 's#kiln-card.js?v=[^ ]*#kiln-card.js?v=$VERSION#' /config/configuration.yaml
  echo yes
fi
")
echo "Card version $VERSION$([ "$CHANGED" = yes ] && echo ' (new)')"

echo "Checking the Home Assistant configuration..."
ssh "$HOST" 'docker exec homeassistant python -m homeassistant --script check_config --config /config | tail -5'

if [ "$CHANGED" = yes ] || [ "$1" = restart ]; then
  ssh "$HOST" 'docker restart homeassistant' >/dev/null
  echo "Home Assistant restarting; reload the Kiln dashboard in about a minute."
else
  echo "Dashboard updated; reload the page."
fi
