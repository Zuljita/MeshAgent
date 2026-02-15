/*
Copyright 2026 MeshCentral

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

var promise = require('promise');

function WaylandPortal(uid) {
    this.uid = uid;
    this.env = {};
    this.bins = { 'dbus-send': 'dbus-send', 'dbus-monitor': 'dbus-monitor' };
    this._ObjectID = 'WaylandPortal';

    this.findBins = function() {
        var self = this;
        ['dbus-send', 'dbus-monitor'].forEach(function(b) {
            try {
                var child = require('child_process').execFile('which', [b]);
                child.stdout.str = ''; child.stdout.on('data', function(c) { this.str += c.toString(); });
                child.waitExit();
                if (child.exitCode == 0 && child.stdout.str.trim() != '') { self.bins[b] = child.stdout.str.trim(); }
            } catch (e) {}
        });
    };

    this.findSessionVars = function() {
        this.findBins();
        var runtimeDir = '/run/user/' + this.uid;
        if (require('fs').existsSync(runtimeDir)) {
            this.env['XDG_RUNTIME_DIR'] = runtimeDir;
            if (require('fs').existsSync(runtimeDir + '/bus')) {
                this.env['DBUS_SESSION_BUS_ADDRESS'] = 'unix:path=' + runtimeDir + '/bus';
            }
        }

        var pids = require('process-manager').getProcess();
        for (var i in pids) {
            var procInfo = require('process-manager').getProcessInfo(pids[i]);
            if (procInfo && procInfo.uid == this.uid) {
                var e = require('user-sessions').getEnvFromPid(pids[i]);
                if (e.WAYLAND_DISPLAY) {
                    this.env['WAYLAND_DISPLAY'] = e.WAYLAND_DISPLAY;
                    if (!this.env['DBUS_SESSION_BUS_ADDRESS']) this.env['DBUS_SESSION_BUS_ADDRESS'] = e.DBUS_SESSION_BUS_ADDRESS;
                    if (!this.env['XDG_RUNTIME_DIR']) this.env['XDG_RUNTIME_DIR'] = e.XDG_RUNTIME_DIR;
                    if (e.XDG_CURRENT_DESKTOP) this.env['XDG_CURRENT_DESKTOP'] = e.XDG_CURRENT_DESKTOP;
                    if (e.DISPLAY) this.env['DISPLAY'] = e.DISPLAY;
                    if (e.XAUTHORITY) this.env['XAUTHORITY'] = e.XAUTHORITY;
                    break; 
                }
            }
        }
        return (this.env['XDG_RUNTIME_DIR'] != null && this.env['DBUS_SESSION_BUS_ADDRESS'] != null);
    };

    this.gnomeSilentHandshake = function() {
        var self = this;
        return new promise(function(resolve, reject) {
            console.log('WaylandPortal: Attempting GNOME Mutter silent handshake...');
            var child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
            child.stdout.str = ''; child.stdout.on('data', function(c) { this.str += c.toString(); });
            child.stdin.write(self.bins['dbus-send'] + ' --session --dest=org.gnome.Mutter.RemoteDesktop --print-reply /org/gnome/Mutter/RemoteDesktop org.gnome.Mutter.RemoteDesktop.CreateSession\nexit\n');
            child.waitExit();
            var m = child.stdout.str.match(/object path "([^"]+)"/);
            if (!m) { reject('GNOME RemoteDesktop unavailable'); return; }
            var sessionPath = m[1];

            child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
            child.stdout.str = ''; child.stdout.on('data', function(c) { this.str += c.toString(); });
            child.stdin.write(self.bins['dbus-send'] + ' --session --dest=org.gnome.Mutter.ScreenCast --print-reply /org/gnome/Mutter/ScreenCast org.gnome.Mutter.ScreenCast.CreateSession\nexit\n');
            child.waitExit();
            m = child.stdout.str.match(/object path "([^"]+)"/);
            if (!m) { reject('GNOME ScreenCast unavailable'); return; }
            var scSessionPath = m[1];

            child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
            child.stdin.write(self.bins['dbus-send'] + ' --session --dest=org.gnome.Mutter.ScreenCast --print-reply ' + scSessionPath + ' org.gnome.Mutter.ScreenCast.Session.RecordMonitor string:0 dict:string:variant:remote-desktop-session-id,string:' + sessionPath.split('/').pop() + '\nexit\n');
            child.waitExit();

            child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
            child.stdout.str = ''; child.stdout.on('data', function(c) { this.str += c.toString(); });
            child.stdin.write(self.bins['dbus-send'] + ' --session --dest=org.gnome.Mutter.ScreenCast --print-reply ' + scSessionPath + ' org.gnome.Mutter.ScreenCast.Session.Start\nexit\n');
            child.waitExit();
            m = child.stdout.str.match(/uint32 (\d+)/);
            if (m && parseInt(m[1]) > 0) { resolve({ nodeId: parseInt(m[1]), env: self.env }); } else { reject('Failed to get node'); }
        });
    };

    this.kdeSilentHandshake = function() {
        var self = this;
        return new promise(function(resolve, reject) {
            console.log('WaylandPortal: Attempting KDE Plasma silent handshake...');
            // KDE KWin ScreenCast interface
            var child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
            child.stdout.str = ''; child.stdout.on('data', function(c) { this.str += c.toString(); });
            // Method: streamOutput(uint32 outputIndex, uint32 cursorMode) -> returns pw_node_id
            // cursorMode: 0=Hidden, 1=Embedded, 2=Metadata
            child.stdin.write(self.bins['dbus-send'] + ' --session --dest=org.kde.KWin --print-reply /ScreenCast org.kde.kwin.ScreenCast.streamOutput uint32:0 uint32:1\nexit\n');
            child.waitExit();
            
            var m = child.stdout.str.match(/uint32 (\d+)/);
            if (m && parseInt(m[1]) > 0) {
                console.log('WaylandPortal: KDE silent handshake successful, node ' + m[1]);
                resolve({ nodeId: parseInt(m[1]), env: self.env });
            } else {
                reject('KDE KWin ScreenCast interface not responsive');
            }
        });
    };

    this.prepareScreencast = function() {
        var self = this;
        return new promise(function(resolve, reject) {
            if (!self.findSessionVars()) {
                reject('Could not identify session environment for UID ' + self.uid);
                return;
            }

            var desktop = self.env['XDG_CURRENT_DESKTOP'] ? self.env['XDG_CURRENT_DESKTOP'].toUpperCase() : '';
            
            if (desktop.indexOf('GNOME') != -1) {
                self.gnomeSilentHandshake().then(resolve, function(err) {
                    console.log('WaylandPortal: GNOME silent failed, falling back.');
                    self.standardPortalHandshake(resolve, reject);
                });
            } else if (desktop.indexOf('KDE') != -1 || desktop.indexOf('PLASMA') != -1) {
                self.kdeSilentHandshake().then(resolve, function(err) {
                    console.log('WaylandPortal: KDE silent failed, falling back.');
                    self.standardPortalHandshake(resolve, reject);
                });
            } else {
                self.standardPortalHandshake(resolve, reject);
            }
        });
    };

    this.standardPortalHandshake = function(resolve, reject) {
        var self = this;
        var child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
        child.stdout.str = ''; child.stdout.on('data', function(c) { this.str += c.toString(); });
        child.stdin.write(self.bins['dbus-send'] + ' --session --dest=org.freedesktop.DBus --print-reply /org/freedesktop/DBus org.freedesktop.DBus.Hello\nexit\n');
        child.waitExit();
        var uniqueName = null;
        var lines = child.stdout.str.split('\n');
        for (var i in lines) { if (lines[i].indexOf('string "') != -1) { uniqueName = lines[i].split('"')[1].replace(/:/g, '').replace(/\./g, '_'); break; } }
        if (!uniqueName) { reject('No unique name'); return; }

        var token = Math.floor(Math.random() * 1000000).toString();
        var sessionHandle = '/org/freedesktop/portal/desktop/session/' + uniqueName + '/mesh' + token;
        var monitor = require('child_process').execFile(self.bins['dbus-monitor'], ["--session", "type='signal',interface='org.freedesktop.portal.Request',member='Response'"], { env: self.env });
        var timeout = setTimeout(function() { monitor.kill(); reject('Portal handshake timed out'); }, 60000);

        monitor.stdout.on('data', function(chunk) {
            var s = chunk.toString();
            if (s.indexOf('meshstart' + token) != -1) {
                var m = s.match(/uint32\s+(\d+)/);
                if (m && parseInt(m[1]) > 0) { clearTimeout(timeout); monitor.kill(); resolve({ nodeId: parseInt(m[1]), env: self.env }); }
            }
        });

        var dbus_cmd = self.bins['dbus-send'] + ' --session --dest=org.freedesktop.portal.Desktop --print-reply /org/freedesktop/portal/desktop ';
        child = require('child_process').execFile('/bin/sh', ['sh'], { env: self.env });
        child.stdin.write(dbus_cmd + 'org.freedesktop.portal.ScreenCast.CreateSession dict:string:variant:session_handle_token,string:mesh' + token + '\n');
        setTimeout(function() {
            child.stdin.write(dbus_cmd + 'org.freedesktop.portal.ScreenCast.SelectSources objpath:' + sessionHandle + ' dict:string:variant:types,uint32:1\n');
            setTimeout(function() {
                child.stdin.write(dbus_cmd + 'org.freedesktop.portal.ScreenCast.Start objpath:' + sessionHandle + ' string:"" dict:string:variant:handle_token,string:meshstart' + token + '\n');
            }, 500);
        }, 500);
    };
}

module.exports = WaylandPortal;
