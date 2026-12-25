// Read-only top bar indicator: "44 W · 3700 RPM", details in its menu.
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';

Gio._promisify(Gio.File.prototype, 'load_contents_async');
Gio._promisify(Gio.File.prototype, 'enumerate_children_async');
Gio._promisify(Gio.FileEnumerator.prototype, 'next_files_async');

const INTERVAL = 2;      // seconds
const AVERAGE = 3;       // charger power is spiky: average this many readings
const AC = '/sys/class/power_supply/ADP0/online';
const BAT = '/sys/class/power_supply/BAT0';
const HWMON = '/sys/devices/platform/tm1701_fan/hwmon';
const ROWS = ['Source', 'Battery', 'Fan A', 'Fan B', 'Inside 1', 'Inside 2', 'Throttle level', 'CPU boost limit'];

export default class Tm1701PowerExtension extends Extension {
    enable() {
        this._cancel = new Gio.Cancellable();
        this._history = [];
        this._online = null;
        this._busy = false;

        this._button = new PanelMenu.Button(0.5, this.metadata.name);
        this._label = new St.Label({
            text: '…',
            y_align: Clutter.ActorAlign.CENTER,
            style: 'font-feature-settings: "tnum";',
        });
        this._button.add_child(this._label);

        this._rows = new Map();
        for (const name of ROWS) {
            const item = new PopupMenu.PopupMenuItem(name, {reactive: false});
            item.label.x_expand = true;
            const value = new St.Label({text: '–', style: 'margin-left: 24px;'});
            item.add_child(value);
            this._button.menu.addMenuItem(item);
            this._rows.set(name, value);
        }
        Main.panel.addToStatusArea(this.uuid, this._button);

        this._tick();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_LOW, INTERVAL, () => {
            this._tick();
            return GLib.SOURCE_CONTINUE;
        });
    }

    disable() {
        GLib.source_remove(this._timer);
        this._timer = null;
        this._cancel.cancel();
        this._cancel = null;
        this._button.destroy();
        this._button = null;
        this._label = null;
        this._rows = null;
        this._history = null;
    }

    _tick() {
        if (this._busy)
            return;
        this._busy = true;
        const cancel = this._cancel;
        this._update(cancel)
            .catch(e => {
                if (!cancel.is_cancelled())
                    console.error(`${this.uuid}: ${e.message}`);
            })
            .finally(() => {
                if (cancel === this._cancel)
                    this._busy = false;
            });
    }

    async _text(path, cancel) {
        try {
            const [bytes] = await Gio.File.new_for_path(path).load_contents_async(cancel);
            return new TextDecoder().decode(bytes).trim();
        } catch {
            return null;    // driver not loaded, or no value right now
        }
    }

    async _number(path, cancel) {
        const text = await this._text(path, cancel);
        return text === null || text === '' ? null : Number(text);
    }

    // The hwmonN number changes when the driver is reloaded.
    async _hwmon(cancel) {
        try {
            const children = await Gio.File.new_for_path(HWMON).enumerate_children_async(
                'standard::name', Gio.FileQueryInfoFlags.NONE, GLib.PRIORITY_LOW, cancel);
            const [info] = await children.next_files_async(1, GLib.PRIORITY_LOW, cancel);
            return info ? `${HWMON}/${info.get_name()}` : null;
        } catch {
            return null;
        }
    }

    async _update(cancel) {
        const h = await this._hwmon(cancel) ?? '/nonexistent';
        const [online, status, batt, input, fanA, fanB, t1, t2, limit, throttle] = await Promise.all([
            this._number(AC, cancel),
            this._text(`${BAT}/status`, cancel),
            this._number(`${BAT}/power_now`, cancel),
            this._number(`${h}/power1_input`, cancel),
            this._number(`${h}/fan1_input`, cancel),
            this._number(`${h}/fan2_input`, cancel),
            this._number(`${h}/temp1_input`, cancel),
            this._number(`${h}/temp2_input`, cancel),
            this._number(`${h}/power2_input`, cancel),
            this._number(`${h}/throttle_level`, cancel),
        ]);
        if (cancel.is_cancelled())
            return;

        // On the charger: what it supplies. On battery: what the battery supplies.
        const micro = online ? input : batt;
        if (online !== this._online || micro === null)
            this._history = [];
        this._online = online;
        if (micro !== null)
            this._history = [...this._history, micro].slice(-AVERAGE);
        const watts = this._history.length
            ? Math.round(this._history.reduce((a, b) => a + b) / this._history.length / 1e6)
            : null;

        const fans = [fanA, fanB].filter(v => v !== null);
        const rpm = fans.length ? Math.round(Math.max(...fans) / 100) * 100 : null;
        const show = (v, unit) => v === null ? '–' : `${v} ${unit}`;

        this._label.text = `${show(watts, 'W')} · ${show(rpm, 'RPM')}`;
        const set = (name, text) => (this._rows.get(name).text = text);
        set('Source', `${online ? 'Charger' : 'Battery'}, ${show(watts, 'W')}`);
        set('Battery', `${status ?? '–'}, ${show(batt === null ? null : (batt / 1e6).toFixed(1), 'W')}`);
        set('Fan A', show(fanA, 'RPM'));
        set('Fan B', show(fanB, 'RPM'));
        set('Inside 1', show(t1 === null ? null : t1 / 1000, '°C'));
        set('Inside 2', show(t2 === null ? null : t2 / 1000, '°C'));
        set('Throttle level', throttle === null ? '–' : `${throttle}${throttle === 0 ? ' (no limit)' : ''}`);
        set('CPU boost limit', show(limit === null ? null : limit / 1e6, 'W'));
    }
}
