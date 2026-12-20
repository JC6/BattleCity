package org.jiangc.bc;

import android.app.Activity;
import android.content.SharedPreferences;
import android.graphics.Rect;
import android.graphics.drawable.BitmapDrawable;
import android.os.Bundle;
import android.view.*;
import android.widget.FrameLayout;
import java.util.EnumSet;
import org.jiangc.bc.input.ControllerManager;
import org.jiangc.bc.input.InputHub;
import org.jiangc.bc.input.InputHub.Button;

public final class GameActivity extends Activity implements ControllerManager.Listener,
        Choreographer.FrameCallback, SurfaceHolder.Callback {
    static { System.loadLibrary("battlecity"); }
    private static native void init();
    private static native void attach(Surface surface);
    private static native void sound(boolean running);
    private static native int advance(int frames, int buttons, int held, int picture);
    private static native int command(int key, int used, int locks);
    private static native int rewind();
    static native float[] layout(int display,int picture,int wall,int used,int locks,float aspect,boolean nintendo);
    static native byte[] snapshot();
    static native byte[] frame(int picture);
    static native boolean restore(byte[] data);

    private static final double STEP = 1e9 * 655171 / 39375000;
    private FrameLayout root;
    private SurfaceView surface;
    private MenuView menu;
    private ControllerManager devices;
    private SharedPreferences preferences;
    private Choreographer clock;
    private boolean resumed, attached, running, holding, resumePressed;
    private int resumePlayer, participants, held, pressed, page;
    private double next;
    int display, picture, wall;
    boolean menuNintendo;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        init();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        clock = Choreographer.getInstance();
        preferences = getSharedPreferences("display",MODE_PRIVATE);
        display = preferences.getInt("mode",0);
        picture = preferences.getInt("picture",0);
        wall = preferences.getInt("wallpaper",0);
        devices = new ControllerManager(this,this);
        root = new FrameLayout(this);
        applyWallpaper();
        surface = new SurfaceView(this);
        surface.getHolder().setFixedSize(256,240);
        surface.getHolder().addCallback(this);
        root.addView(surface);
        menu = new MenuView(this);
        menu.setVisibility(View.GONE);
        root.addView(menu);
        root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob) -> resize(r-l,b-t));
        setContentView(root);
    }

    private void applyWallpaper() {
        if (wall==3) { root.setBackgroundColor(0xff000000); return; }
        int id=wall==1?R.drawable.battle_stars:wall==2?R.drawable.battle_symbols:R.drawable.battle_surround;
        BitmapDrawable bg=(BitmapDrawable)getDrawable(id).mutate();
        bg.setGravity(Gravity.FILL);
        bg.setFilterBitmap(true);
        root.setBackground(bg);
    }

    private void resize(int width,int height) {
        if (width==0 || height==0) return;
        float aspect=display==2?256f/224:4f/3;
        int w=display==3?width:Math.min(width,Math.round(height*(display==1?1f:.83f)*aspect));
        int visible=display==3?height:Math.round(w/aspect);
        int full=Math.round(visible*240f/224);
        int crop=(full-visible)/2;
        surface.setLayoutParams(new FrameLayout.LayoutParams(w,full,Gravity.CENTER));
        surface.setClipBounds(new Rect(0,crop,w,crop+visible));
    }

    private void schedule() {
        boolean play=attached && resumed && hasWindowFocus() && !holding && page==0;
        if (play==running) return;
        running=play;
        sound(play);
        if (play) {
            next=0;
            clock.postFrameCallback(this);
        } else {
            clock.removeFrameCallback(this);
            held=pressed=0;
        }
    }

    @Override public void doFrame(long time) {
        if (!running) return;
        if (next==0 || time-next>1e9) next=time;
        if (time>=next) {
            int count=Math.min(5,1+(int)((time-next)/STEP));
            setParticipants(advance(count,held|pressed,held,picture));
            pressed=0;
            next+=count*STEP;
        }
        clock.postFrameCallback(this);
    }

    @Override public void surfaceCreated(SurfaceHolder holder) {
        attach(holder.getSurface());
        attached=true;
        schedule();
    }
    @Override public void surfaceChanged(SurfaceHolder holder,int format,int width,int height) {
        if (attached) advance(0,0,0,picture);
    }
    @Override public void surfaceDestroyed(SurfaceHolder holder) {
        attached=false;
        schedule();
        attach(null);
    }

    @Override protected void onResume() {
        super.onResume();
        resumed=true;
        schedule();
    }
    @Override protected void onPause() {
        resumed=false;
        interrupt(-1);
        super.onPause();
    }
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (devices==null) return;
        if (focused) {
            getWindow().getInsetsController().hide(WindowInsets.Type.systemBars());
            schedule();
        } else interrupt(-1);
    }
    @Override protected void onDestroy() {
        resumed=false;
        schedule();
        devices.close();
        super.onDestroy();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        return (devices!=null && devices.key(e)) || super.dispatchKeyEvent(e);
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        return (devices!=null && devices.motion(e)) || super.dispatchGenericMotionEvent(e);
    }

    private void prepareTitle() {
        devices.hub.prepareMenu();
        devices.hub.clear();
        held=pressed=resumePlayer=0;
        resumePressed=false;
    }
    private void setParticipants(int count) {
        if (count==0 && participants!=0) prepareTitle();
        participants=count;
    }

    private void interrupt(int player) {
        if (participants>0 && player<participants) {
            holding=true;
            if (player>=0) resumePlayer=player;
        }
        resumePressed=false;
        devices.hub.clear();
        held=pressed=0;
        schedule();
    }
    @Override public void onControllerDisconnected(int player) {
        if (participants==0) prepareTitle();
        else if (player<participants) interrupt(player);
    }
    private boolean canResume() {
        if (!resumed || !hasWindowFocus()) return false;
        for (int i=0;i<participants;++i) {
            InputHub.Controller pad=devices.hub.playerController(i);
            if (pad==null || !pad.readyForResume() || (i!=resumePlayer && pad.startHeld())) return false;
        }
        return true;
    }
    @Override public void onButtons(int id,EnumSet<Button> buttons) {
        if (holding && devices.hub.player(id)==resumePlayer && buttons.contains(Button.START) && canResume())
            resumePressed=true;
    }

    private int connected;
    @Override public void onInputChanged() {
        if (!resumed || !hasWindowFocus()) {
            devices.hub.clear();
            return;
        }
        int mask=devices.hub.joinActiveControllers();
        if (mask!=connected) {
            connected=mask;
            if (page==8) menu.showPage(page,connected);
        }
        if (holding) {
            if (!canResume()) resumePressed=false;
            if (resumePressed && !devices.hub.playerController(resumePlayer).startHeld()) {
                resumePressed=holding=false;
                resumePlayer=0;
                devices.hub.clear();
                schedule();
            }
            return;
        }
        int nextHeld=0;
        for (int i=0;i<2;i++) {
            InputHub.Controller pad=devices.hub.playerController(i);
            if (pad==null) continue;
            EnumSet<Button> keys=pad.portButtons();
            boolean nintendo=pad.isNintendo();
            int bits=0;
            for (Button key:keys) {
                bits |= switch(key) {
                    case A -> page!=0||nintendo?1:2;
                    case B -> page!=0||nintendo?2:1;
                    case SELECT -> 4;
                    case START -> 8;
                    case UP -> 16;
                    case DOWN -> 32;
                    case LEFT -> 64;
                    case RIGHT -> 128;
                    case L1 -> 1<<8;
                    case R1 -> 1<<9;
                    case X -> nintendo?0:1<<10;
                    case Y -> nintendo?1<<10:0;
                    default -> 0;
                };
            }
            int port=((bits&255)<<(8*i))|((bits&~255)<<8);
            // Use the last menu action, ignoring held buttons and game-only inputs.
            int menuKeys=1<<16; // L
            if (page!=0) menuKeys|=(0xf3<<(8*i))|(1<<18); // D-pad, A/B and write protection
            if ((port & ~held & menuKeys)!=0) menuNintendo=nintendo;
            nextHeld|=port;
        }
        int edge=nextHeld & ~held;
        held=nextHeld;
        menu.fast=(held & 0x2020)!=0;
        if ((edge & (1<<16))!=0) menuKey(1);
        else if (page!=0) {
            int both=(edge|(edge>>8))&255;
            if ((both&16)!=0) menuKey(3);
            else if ((both&32)!=0) menuKey(4);
            else if ((both&64)!=0) menuKey(5);
            else if ((both&128)!=0) menuKey(6);
            else if ((edge&(1<<18))!=0) menuKey(8);
            else if ((both&3)!=0) menuKey((both&1)!=0?7:2);
        } else if (running && (edge & (1<<17))!=0) {
            int count=rewind();
            if (count>=0) {
                setParticipants(count);
                devices.hub.clear();
                held=pressed=0;
            }
        } else if (running) pressed|=edge&65535;
    }

    void menuKey(int key) {
        if (page==0) menu.open();
        int state=command(key,menu.used(),menu.locks());
        int action=state>>>16,index=(state>>4)&15;
        boolean close=switch(action) {
            case 1 -> menu.save((state>>12)&15);
            case 2 -> {
                if (!menu.load(index)) yield false;
                setParticipants(advance(0,0,0,picture));
                yield true;
            }
            case 3 -> { menu.toggle(index); yield false; }
            case 4 -> { setParticipants(0); yield true; }
            case 5 -> { display=index; resize(root.getWidth(),root.getHeight()); yield false; }
            case 6 -> { wall=index; applyWallpaper(); yield false; }
            case 7 -> { picture^=1<<(index-4); yield false; }
            default -> false;
        };
        if (action>=5) preferences.edit().putInt("mode",display).putInt("picture",picture).putInt("wallpaper",wall).apply();
        if (close) state=command(11,0,0);
        int prior=page;
        page=state&15;
        if ((prior==8)!=(page==8)) devices.hub.setRegistering(page==8);
        if (prior==0 || page==0) {
            devices.hub.clear();
            held=pressed=0;
        }
        menu.showPage(page,connected);
        schedule();
    }
}
