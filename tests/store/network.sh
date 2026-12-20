#!/usr/bin/env bash
# Only run as the entry point of the throwaway CI network namespace.
set -euo pipefail
[[ -f /.dockerenv && $ANDROID_AVD_HOME == "$PWD/avd" && $AOTC_DAILY == 1 && $AOTC_QQ == 1 ]]
# The CI network is IPv4-only. Refuse a second path to the host.
if grep -qv ' lo$' /proc/net/if_inet6 2>/dev/null; then
  echo "Unexpected IPv6 interface in disposable network" >&2
  exit 1
fi
iptables -P OUTPUT DROP
iptables -A OUTPUT -o lo -j ACCEPT
for net in 0.0.0.0/8 10.0.0.0/8 100.64.0.0/10 169.254.0.0/16 172.16.0.0/12 192.168.0.0/16 224.0.0.0/4 240.0.0.0/4; do
  iptables -A OUTPUT -d "$net" -j REJECT
done
iptables -A OUTPUT -p udp --dport 53 -j ACCEPT
iptables -A OUTPUT -p tcp -m multiport --dports 53,80,443 -j ACCEPT
exec setpriv --no-new-privs --bounding-set=-net_admin,-net_raw bash -c 'python3 test_driver.py && bash run.sh'
