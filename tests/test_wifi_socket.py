"""Exercise the native Unix datagram path with a fake wpa_supplicant."""
import os
import socket
import subprocess
import sys
import tempfile
import threading


def main():
    commands = []
    ssid = "Pocket 实验室".encode("utf-8")
    escaped_ssid = b"".join(b"\\x%02x" % byte for byte in ssid)
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, "wlan0")
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as server:
            server.bind(path)
            server.settimeout(0.2)
            done = threading.Event()

            def serve():
                while not done.is_set():
                    try:
                        command, peer = server.recvfrom(65536)
                    except socket.timeout:
                        continue
                    commands.append(command)
                    if command == b"SCAN_RESULTS":
                        reply = b"bssid / frequency / signal level / flags / ssid\n"
                        reply += b"aa:bb:cc:dd:ee:ff\t2412\t-35\t[WPA2-PSK-CCMP][ESS]\t" + escaped_ssid + b"\n"
                    elif command == b"ADD_NETWORK":
                        reply = b"7\n"
                    elif command == b"STATUS":
                        reply = b"wpa_state=COMPLETED\nid=7\nssid=" + escaped_ssid + b"\nip_address=192.0.2.10\n"
                    else:
                        reply = b"OK\n"
                    server.sendto(reply, peer)

            thread = threading.Thread(target=serve, daemon=True)
            thread.start()
            try:
                subprocess.run([sys.argv[1], "socketIntegration"], check=True, timeout=20,
                               env={**os.environ, "POCKET_WIFI_TEST_SOCKET": path})
            finally:
                done.set()
                thread.join(2)
    assert commands[:7] == [b"SCAN", b"SCAN_RESULTS", b"ADD_NETWORK",
                            b"SET_NETWORK 7 ssid " + ssid.hex().encode(),
                            b"SET_NETWORK 7 key_mgmt WPA-PSK",
                            b'SET_NETWORK 7 psk "demo-password"', b"SELECT_NETWORK 7"]
    assert b"SAVE_CONFIG" in commands
    print("wpa_supplicant datagram integration passed")


if __name__ == "__main__":
    main()
