# Running the central account server

1. Build: CI uploads `ngm-central-linux-x86_64` (or `cargo build --release -p ngm-central`).
2. `useradd --system --no-create-home ngm-central`, copy the binary to `/opt/ngm-central/`.
3. Install `ngm-central.service` into `/etc/systemd/system/`, then `systemctl enable --now ngm-central`.
4. Put `nginx-ngm-central.conf` (with your host name) into nginx, then
   `certbot --nginx -d HOST`. Without a domain, `<ip-with-dashes>.sslip.io` works.
5. Open UDP 27460 (consoles log in there).
6. `journalctl -u ngm-central` prints `ticket_key`: put it into `OFFICIAL_CENTRAL_KEY`
   (`protocol/src/lib.rs`) and the address into `NGM_CENTRAL_ADDRESS`
   (`client/core/include/ngm_central.h`); put `https://HOST` into `site/config.js`.

Back up `/var/lib/ngm-central` (accounts and the signing key). A lost signing
key means every game server needs the new key.
