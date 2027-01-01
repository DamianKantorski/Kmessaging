#!/usr/bin/env python3
"""A network that sends by itself, for the trial: every few seconds the time, to
whoever is connected.  push-server.py <port> <seconds>"""
import socket, sys, threading, time

def serve(c):
    try:
        while True:
            c.sendall(b'%d\n' % (time.time() * 1000)); time.sleep(float(sys.argv[2]))
    except OSError:
        pass

s = socket.create_server(('127.0.0.1', int(sys.argv[1])))
while True:
    threading.Thread(target=serve, args=(s.accept()[0],), daemon=True).start()
