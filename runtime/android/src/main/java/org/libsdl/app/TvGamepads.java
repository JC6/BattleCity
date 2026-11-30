package org.libsdl.app;

import android.app.Activity;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

import org.jiangc.bc.input.ControllerManager;
import org.jiangc.bc.input.ControllerProfile;
import org.jiangc.bc.input.InputHub;
import org.jiangc.bc.input.InputHub.Button;

import java.util.EnumSet;

/** Keep the two NES controller ports present even when their physical pads change. */
public final class TvGamepads implements ControllerManager.Listener {
    public interface Session {
        int participants();
        boolean foreground();
        void hold(boolean paused);
        void hint(String text);
    }
    private static final String TAG = "BattleCityPad";
    private static volatile TvGamepads current;
    private final Activity activity;
    private final Session session;
    private final ControllerManager devices;
    private final Port[] ports = { new Port(1), new Port(2) };
    private volatile boolean registered;
    private boolean menuVisible;
    private int heldPlayers, resumePlayer = -1, disconnected = -1;

    public TvGamepads(Activity activity, Session session) {
        this.activity = activity;
        this.session = session;
        devices = new ControllerManager(activity, null, Log.isLoggable(TAG, Log.DEBUG));
        devices.attach(this);
        current = this;
    }

    // MAME enumerates devices once and only reopens known devices on hotplug.
    // SDL calls this from its serialized joystick poll, before MAME opens the ports.
    static void pollInputDevices() {
        TvGamepads pads = current;
        if (pads == null || pads.registered) return;
        for (Port port : pads.ports) port.register();
        pads.registered = true;
        pads.activity.runOnUiThread(() -> {
            if (current == pads) pads.onInputChanged();
        });
    }

    static boolean owns(InputDevice device) {
        if (device == null || device.isVirtual() || "virtual-search".equals(device.getName())) return false;
        ControllerProfile profile = ControllerProfile.detectPad(device.getVendorId(), device.getProductId(),
                device.getName(), device.getSources());
        // Keep sensor-only siblings out of SDL's own enumeration as well.
        return profile.isNintendo() || profile.accepts(false, device.getSources(), device.getName());
    }

    public boolean key(KeyEvent event) {
        return owns(event.getDevice()) && devices.key(event, true);
    }

    public boolean motion(MotionEvent event) {
        return owns(event.getDevice()) && devices.motion(event);
    }

    public void showMenu(boolean visible) {
        if (menuVisible == visible) return;
        releaseButtons();
        menuVisible = visible;
    }

    public void releaseButtons() {
        devices.clear();
        onInputChanged();
    }

    public void close() {
        if (current == this) current = null;
        if (heldPlayers != 0) session.hold(false);
        releaseButtons();
        devices.close();
    }

    public void interrupt(int player) {
        int count = heldPlayers == 0 ? session.participants() : heldPlayers;
        if (count == 0 || player >= count) return;
        if (player >= 0) disconnected = player;
        heldPlayers = count;
        resumePlayer = -1;
        session.hold(true);
        for (Port port : ports) if (registered) port.send(EnumSet.noneOf(Button.class));
        updateHold();
    }

    private boolean readyToResume() {
        if (!session.foreground()) return false;
        int player = disconnected >= 0 ? disconnected : 0;
        for (int i = 0; i < heldPlayers; ++i) {
            InputHub.Controller pad = devices.hub.playerController(i);
            if (pad == null || !pad.readyForResume()) return false;
            if (i != player && pad.held().contains(Button.START)) return false;
        }
        return true;
    }

    private void updateHold() {
        for (int i = 0; i < heldPlayers; ++i) {
            if (devices.hub.playerController(i) == null) {
                resumePlayer = -1;
                session.hint("Paused   ·   Reconnect Player " + (i + 1));
                return;
            }
        }
        if (!readyToResume()) resumePlayer = -1;
        if (resumePlayer >= 0 && !devices.hub.playerController(resumePlayer).held().contains(Button.START)) {
            heldPlayers = 0;
            disconnected = resumePlayer = -1;
            releaseButtons();
            session.hint("");
            session.hold(false);
            return;
        }
        int player = disconnected >= 0 ? disconnected : 0;
        session.hint("Paused   ·   Player " + (player + 1) + "   ·   Release controls, then press "
                + (ports[player].nintendo ? "+" : "Start"));
    }

    @Override
    public void onInputChanged() {
        // Discovery and idle axis reports cannot claim P1. The first actual input
        // binds a complete logical controller, just as + joins at the old title.
        for (InputHub.Device device : devices.hub.devices()) {
            InputHub.Controller pad = devices.hub.controller(device.id);
            if (pad != null && pad.ready() && devices.hub.player(device.id) < 0 && !pad.held().isEmpty()) {
                devices.hub.join(device.id);
            }
        }
        for (int i = 0; i < ports.length; i++) {
            Port port = ports[i];
            InputHub.Controller pad = devices.hub.playerController(i);
            if (pad != port.owner) {
                if (port.owner != null) {
                    if (registered) port.send(EnumSet.noneOf(Button.class));
                    Log.i(TAG, "Player " + port.player + " disconnected");
                }
                port.owner = pad;
                if (pad != null) {
                    port.nintendo = devices.hub.device(pad.deviceIds().get(0)).profile.isNintendo();
                    Log.i(TAG, "Player " + port.player + (port.used ? " reconnected" : " connected"));
                    port.used = true;
                }
            }
            if (heldPlayers == 0 && registered && pad != null) port.send(port.layout(pad.held(), menuVisible));
        }
        if (heldPlayers != 0) updateHold();
    }

    @Override public void onButtons(int id, EnumSet<Button> pressed, boolean gamepad) {
        int player = devices.hub.player(id);
        if (heldPlayers != 0 && player == (disconnected >= 0 ? disconnected : 0)
                && pressed.contains(Button.START) && readyToResume()) resumePlayer = player;
    }
    @Override public void onControllerDisconnected(int player) { interrupt(player); }

    private static final class Port {
        // SDL Android button indices 0..14 cover face, menu, sticks, shoulders and D-pad.
        private static final int BUTTON_MASK = 0x7fff & ~(1 << 5);
        final int player, id;
        InputHub.Controller owner;
        boolean used, nintendo;
        EnumSet<Button> held = EnumSet.noneOf(Button.class);

        Port(int player) {
            this.player = player;
            this.id = Integer.MAX_VALUE - player;
        }

        void register() {
            SDLControllerManager.nativeAddJoystick(id, "Battle City Player " + player, "P" + player + "-BattleCity",
                    0, 0, BUTTON_MASK, 0, 0, 1, false, false, false, false);
        }

        EnumSet<Button> layout(EnumSet<Button> buttons, boolean menu) {
            if (nintendo) {
                // NES A is MAME button 2. The system menu confirms with button 1.
                if (!menu) swap(buttons, Button.A, Button.B);
                swap(buttons, Button.X, Button.Y);
            }
            return buttons;
        }

        private static void swap(EnumSet<Button> buttons, Button first, Button second) {
            boolean a = buttons.remove(first);
            boolean b = buttons.remove(second);
            if (a) buttons.add(second);
            if (b) buttons.add(first);
        }

        void send(EnumSet<Button> next) {
            if (next.equals(held)) return;
            for (Button button : Button.values()) {
                if (next.contains(button) == held.contains(button)) continue;
                int code = switch (button) {
                    case UP -> KeyEvent.KEYCODE_DPAD_UP;
                    case DOWN -> KeyEvent.KEYCODE_DPAD_DOWN;
                    case LEFT -> KeyEvent.KEYCODE_DPAD_LEFT;
                    case RIGHT -> KeyEvent.KEYCODE_DPAD_RIGHT;
                    case A -> KeyEvent.KEYCODE_BUTTON_A;
                    case B -> KeyEvent.KEYCODE_BUTTON_B;
                    case X -> KeyEvent.KEYCODE_BUTTON_X;
                    case Y -> KeyEvent.KEYCODE_BUTTON_Y;
                    case START -> KeyEvent.KEYCODE_BUTTON_START;
                    case SELECT -> KeyEvent.KEYCODE_BUTTON_SELECT;
                    case L1 -> KeyEvent.KEYCODE_BUTTON_L1;
                    case R1 -> KeyEvent.KEYCODE_BUTTON_R1;
                    case L3 -> KeyEvent.KEYCODE_BUTTON_THUMBL;
                    case R3 -> KeyEvent.KEYCODE_BUTTON_THUMBR;
                    default -> 0;
                };
                if (code == 0) continue;
                if (next.contains(button)) SDLControllerManager.onNativePadDown(id, code, 0);
                else SDLControllerManager.onNativePadUp(id, code, 0);
                if (Log.isLoggable(TAG, Log.DEBUG)) Log.d(TAG, "Player " + player + " SDL " + button + "=" + next.contains(button));
            }
            held = next;
        }
    }
}
