"""Replaces the running NextGenM PS5 payload with a new build.

  python tools/ps5_redeploy.py <ps5-ip> <nextgenm.elf>

Stops the old payload (pid from /data/nextgenm/client.pid, written by the
payload) through ngm-probe, then sends the new one to the ELF loader.
Needs ngm-probe (port 9050), the FTP server (2121) and the loader (9021)."""
import ftplib, io, sys, time
import ngm_probe as p


def old_pid(ip):
    try:
        f = ftplib.FTP()
        f.connect(ip, 2121, timeout=10)
        f.login()
        buf = io.BytesIO()
        f.retrbinary("RETR /data/nextgenm/client.pid", buf.write)
        f.quit()
        return int(buf.getvalue().decode().strip())
    except Exception:
        return None


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    ip, elf = sys.argv[1], sys.argv[2]
    s, f = p.connect(ip)
    pid = old_pid(ip)
    ps = p.command(s, f, "ps")
    if pid and any(l.split()[:1] == [str(pid)] and "payload.elf" in l and "0.0MiB" not in l for l in ps.splitlines()):
        print("stopping old payload, pid", pid, p.command(s, f, f"syscall {pid} 37 {pid} 9").strip())
        time.sleep(2)
    else:
        print("no running NextGenM payload found")
    p.main(["", ip, "deploy", elf])
    return 0


if __name__ == "__main__":
    sys.exit(main())
