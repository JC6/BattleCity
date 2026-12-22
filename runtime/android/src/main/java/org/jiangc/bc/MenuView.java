package org.jiangc.bc;

import android.graphics.*;
import android.util.AtomicFile;
import android.util.Log;
import android.view.View;
import java.io.*;
import java.nio.ByteBuffer;
import java.text.SimpleDateFormat;
import java.util.*;
import org.json.JSONArray;
import org.json.JSONException;

/** Rasterize the shared layout once per menu change, except for scrolling credits. */
final class MenuView extends View {
    private final GameActivity host;
    private final Paint paint=new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Rect src=new Rect();
    private final RectF dst=new RectF();
    private final Bitmap[] walls=new Bitmap[3];
    private String[] labels;
    private final Map<Integer,Glyph> glyphs=new HashMap<>();
    private final List<Credit> credits=new ArrayList<>();
    private int fontHeight;
    private record Glyph(Bitmap bitmap,int advance,int x,int y) {}
    private record Credit(int offset,int size,String text) {}
    private record Card(byte[] data,Bitmap preview,long date,boolean locked) {}
    private final Card[] cards=new Card[4];
    private Bitmap atlas,screen;
    private int screenPicture;
    private int page,connected;
    private float scale,distance;
    private long previous,ended;
    boolean fast;

    MenuView(GameActivity activity) {
        super(activity);
        host=activity;
    }

    private byte[] resource(String name) throws IOException {
        try(InputStream stream=getResources().getAssets().open(name)) { return stream.readAllBytes(); }
    }
    private Bitmap image(String name) throws IOException {
        try(InputStream stream=getResources().getAssets().open(name)) { return BitmapFactory.decodeStream(stream); }
    }
    void open() {
        if (atlas!=null) return;
        try {
            boolean large=getHeight()>720 || host.getResources().getDisplayMetrics().heightPixels>720;
            scale=large?1.5f:1;
            atlas=image(large?"menu-1080.png":"menu-720.png");
            JSONArray strings=new JSONArray(new String(resource("labels.json"),java.nio.charset.StandardCharsets.UTF_8));
            labels=new String[strings.length()];
            for(int i=0;i<labels.length;i++)labels[i]=strings.getString(i);
            readFont(ByteBuffer.wrap(resource("menu-regular.bdc")));
        } catch(IOException|JSONException e) { throw new IllegalStateException("Menu assets",e); }
        for(int i=0;i<4;i++)cards[i]=read(i);
    }
    private void readFont(ByteBuffer b) {
        int count=b.getInt(20),at=32+16*count;
        fontHeight=b.getShort(24);
        for(int i=0;i<count;i++){
            int p=32+16*i,w=b.getShort(p+12),h=b.getShort(p+14);
            Bitmap glyph=null;
            if(w*h>0){
                int[] ink=new int[w*h];
                for(int k=0;k<ink.length;k++)if((b.get(at+(k>>3))&(128>>(k&7)))!=0)ink[k]=Color.WHITE;
                glyph=Bitmap.createBitmap(ink,w,h,Bitmap.Config.ARGB_8888).extractAlpha();
            }
            glyphs.put(b.getInt(p),new Glyph(glyph,b.getShort(p+4),b.getShort(p+8),
                    fontHeight+b.getShort(26)-b.getShort(p+10)-h));
            at+=(w*h+7)/8;
        }
    }
    private void label(Canvas canvas,String text,float x,float y,float size,int color){
        float width=0;
        for(int i=0;i<text.length();i++)width+=glyphs.getOrDefault((int)text.charAt(i),glyphs.get(63)).advance;
        canvas.save();
        canvas.translate(x,y-size/2);
        canvas.scale(size/fontHeight,size/fontHeight);
        paint.setColor(color);
        float pen=-width/2;
        for(int i=0;i<text.length();i++){
            Glyph g=glyphs.getOrDefault((int)text.charAt(i),glyphs.get(63));
            if(g.bitmap!=null)canvas.drawBitmap(g.bitmap,pen+g.x,g.y,paint);
            pen+=g.advance;
        }
        canvas.restore();
        paint.setColor(Color.WHITE);
    }
    int used(){
        int bits=0;
        for(int i=0;i<4;i++)if(cards[i]!=null)bits|=1<<i;
        return bits;
    }
    int locks(){
        int bits=0;
        for(int i=0;i<4;i++)if(cards[i]!=null&&cards[i].locked)bits|=1<<i;
        return bits;
    }
    private AtomicFile slot(int i){return new AtomicFile(new File(host.getFilesDir(),"slot-"+i+".bc2"));}
    private static Bitmap preview(byte[] data){
        Bitmap image=Bitmap.createBitmap(256,240,Bitmap.Config.ARGB_8888);
        image.copyPixelsFromBuffer(ByteBuffer.wrap(data));
        return image;
    }
    private Card read(int i){
        try(DataInputStream in=new DataInputStream(slot(i).openRead())){
            long date=in.readLong();
            boolean locked=in.readBoolean();
            int n=in.readUnsignedShort();
            if(n<8||n>6144)throw new IOException("Bad state size");
            byte[] data=new byte[n], pixels=new byte[256*240*4];
            in.readFully(data);in.readFully(pixels);
            return new Card(data,preview(pixels),date,locked);
        }catch(FileNotFoundException e){return null;}
        catch(IOException e){Log.w("BattleCity","Cannot read slot "+i,e);return null;}
    }
    private boolean write(int i,Card card){
        AtomicFile file=slot(i);
        FileOutputStream stream=null;
        try{
            stream=file.startWrite();
            DataOutputStream out=new DataOutputStream(stream);
            out.writeLong(card.date);out.writeBoolean(card.locked);
            out.writeShort(card.data.length);out.write(card.data);
            ByteBuffer pixels=ByteBuffer.allocate(256*240*4);
            card.preview.copyPixelsToBuffer(pixels);
            out.write(pixels.array());out.flush();
            file.finishWrite(stream);cards[i]=card;
            return true;
        }catch(IOException e){
            file.failWrite(stream);Log.w("BattleCity","Cannot write slot "+i,e);return false;
        }
    }
    boolean save(int i){
        return (cards[i]==null||!cards[i].locked) && write(i,new Card(GameActivity.snapshot(),
                preview(GameActivity.frame(0)),System.currentTimeMillis(),false));
    }
    void toggle(int i){
        Card c=cards[i];
        if(c!=null)write(i,new Card(c.data,c.preview,c.date,!c.locked));
    }
    boolean load(int i){return cards[i]!=null&&GameActivity.restore(cards[i].data);}

    void showPage(int value,int mask) {
        if(value==0)screen=null;
        if(value==6 && (screen==null || screenPicture!=host.picture)){
            screenPicture=host.picture;
            screen=preview(GameActivity.frame(screenPicture));
        }
        try {
            if(value==7 && walls[0]==null)
                for(int i=0;i<walls.length;i++) walls[i]=image("wall"+i+".jpg");
            if(value==9 && credits.isEmpty()){
                JSONArray lines=new JSONArray(new String(resource("staff.json"),java.nio.charset.StandardCharsets.UTF_8));
                for(int i=0;i<lines.length();i++){
                    JSONArray row=lines.getJSONArray(i);
                    credits.add(new Credit(row.getInt(0),row.getInt(1),row.getString(2)));
                }
            }
        } catch(IOException|JSONException e) { throw new IllegalStateException("Menu assets",e); }
        if(value==9&&page!=9){distance=0;ended=0;previous=android.os.SystemClock.uptimeMillis();}
        page=value;connected=mask;
        setVisibility(page==0?GONE:VISIBLE);
        invalidate();
    }
    private void scroll(Canvas canvas) {
        long now=android.os.SystemClock.uptimeMillis();
        int limit=credits.get(credits.size()-1).offset+360;
        distance=Math.min(limit,distance+Math.min(250,now-previous)*(fast?.64f:.08f));
        previous=now;
        if(distance==limit) {
            if(ended==0)ended=now;
            if(now-ended>=4000){post(()->{if(page==9)host.menuKey(2);});return;}
        }
        for(Credit line:credits){
            float y=720+line.offset-distance;
            if(y<0)continue;
            if(y>720)break;
            int alpha=Math.round(255*Math.min(1f,Math.min(y,720-y)/52));
            label(canvas,line.text,640,y,line.size,(alpha<<24)|(line.offset==96?0x00b4d9:0xffffff));
        }
        postInvalidateOnAnimation();
    }
    private static final int[] COLORS={Color.BLACK,0xff033278,0xff58bfff,0xff03184e,0xff000002,Color.WHITE,0xff80ade7};
    @Override protected void onDraw(Canvas canvas){
        if(page==0)return;
        canvas.drawColor(page==9?Color.BLACK:0xff0a0a0a);
        float zoom=Math.min(getWidth()/1280f,getHeight()/720f);
        canvas.translate((getWidth()-1280*zoom)/2,(getHeight()-720*zoom)/2);
        canvas.scale(zoom,zoom);
        if(page==9){scroll(canvas);return;}
        float[] list=GameActivity.layout(host.display,host.picture,host.wall,used(),locks(),
                (float)getWidth()/getHeight(),host.menuNintendo);
        for(int i=1;i<list.length;i+=9){
            int kind=(int)list[i],a=(int)list[i+5],b=(int)list[i+6];
            float x=list[i+1],y=list[i+2],w=list[i+3],h=list[i+4];
            dst.set(x,y,x+w,y+h);
            paint.setColor(Color.WHITE);
            switch(kind){
                case 1 -> {
                    src.set(Math.round(a*scale),Math.round(b*scale),Math.round((a+list[i+7])*scale),Math.round((b+list[i+8])*scale));
                    canvas.drawBitmap(atlas,src,dst,paint);
                }
                case 2 -> {paint.setColor(COLORS[a]);canvas.drawRoundRect(dst,b,b,paint);}
                case 3 -> {
                    String text=a==0?new SimpleDateFormat("yyyy/MM/dd",Locale.ROOT).format(new Date(cards[b].date)):
                        labels[a].replace("%d",String.valueOf(b));
                    label(canvas,text,x,y,w,COLORS[(int)list[i+7]]);
                }
                case 4,6 -> {
                    src.set(0,8,256,232);
                    paint.setFilterBitmap(kind==4||(host.picture&1)!=0);
                    canvas.drawBitmap(kind==4?cards[a].preview:screen,src,dst,paint);
                    paint.setFilterBitmap(true);
                }
                case 5 -> { if(a<walls.length)canvas.drawBitmap(walls[a],null,dst,paint); }
            }
        }
        if(page==8)for(int p=0;p<2;p++)if((connected&(1<<p))!=0){
            paint.setColor(COLORS[2]);canvas.drawCircle(455+370*p,455,5,paint);
        }
    }
}
