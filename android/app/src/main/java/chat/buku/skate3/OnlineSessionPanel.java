package chat.buku.skate3;

import android.app.AlertDialog;
import android.graphics.Color;
import android.text.InputFilter;
import android.widget.*;
import org.json.*;
import java.util.ArrayList;

/** Native session events supply the roster/chat; UI never fabricates peers. */
final class OnlineSessionPanel {
    private final Skate3Activity activity;
    private final ArrayList<String> history = new ArrayList<>();
    private JSONArray players = new JSONArray();
    private int self;
    private AlertDialog dialog;
    private LinearLayout roster;
    private TextView transcript;
    private String nickname;

    OnlineSessionPanel(Skate3Activity activity) {
        this.activity = activity;
        nickname = activity.getSharedPreferences("online_profile",0)
            .getString("nickname",android.os.Build.MODEL);
    }
    private boolean send(String event, Object... args) {
        JSONArray values=new JSONArray(); for(Object arg:args)values.put(arg);
        boolean accepted=Skate3Activity.nativeOnlineSend(event,values.toString());
        if(!accepted)Toast.makeText(activity,"Connection unavailable. Try again shortly.",Toast.LENGTH_SHORT).show();
        return accepted;
    }
    void poll() {
        String[] events=Skate3Activity.nativeOnlinePoll();
        if(events==null)return;
        for(int i=0;i+1<events.length;i+=2)try {
            JSONArray args=new JSONArray(events[i+1]);
            switch(events[i]) {
                case "social:roster": {
                    JSONObject state=args.getJSONObject(0);
                    self=state.getInt("self");players=state.getJSONArray("players");
                    for(int j=0;j<players.length();j++) {
                        JSONObject p=players.getJSONObject(j);
                        if(p.getInt("id")==self&&!nickname.equals(p.getString("name")))send("social:name",nickname);
                    }
                    renderRoster();break;
                }
                case "social:chat": {
                    JSONObject chat=args.getJSONObject(0);
                    history.add(chat.getString("name")+": "+chat.getString("text"));
                    while(history.size()>60)history.remove(0);
                    renderChat();break;
                }
                case "social:notice": Toast.makeText(activity,args.getString(0),Toast.LENGTH_LONG).show();break;
                default: break;
            }
        }catch(JSONException ignored) { /* Malformed server UI events cannot crash gameplay. */ }
    }
    void show() {
        if(dialog!=null&&dialog.isShowing())return;
        LinearLayout content=new LinearLayout(activity);content.setOrientation(LinearLayout.VERTICAL);content.setPadding(24,8,24,8);
        Button rename=new Button(activity);rename.setText("Nickname: "+nickname);
        rename.setOnClickListener(v->{
            EditText entry=new EditText(activity);entry.setSingleLine(true);entry.setText(nickname);entry.setFilters(new InputFilter[]{new InputFilter.LengthFilter(24)});
            new AlertDialog.Builder(activity).setTitle("Your nickname").setView(entry).setNegativeButton("Cancel",null)
                .setPositiveButton("Save",(d,w)->{
                    String name=entry.getText().toString().trim();
                    if(name.isEmpty()||name.getBytes(java.nio.charset.StandardCharsets.UTF_8).length>32){Toast.makeText(activity,"Choose a shorter nickname.",Toast.LENGTH_SHORT).show();return;}
                    nickname=name;activity.getSharedPreferences("online_profile",0).edit().putString("nickname",name).apply();rename.setText("Nickname: "+name);send("social:name",name);
                }).show();
        });content.addView(rename);
        roster=new LinearLayout(activity);roster.setOrientation(LinearLayout.VERTICAL);content.addView(roster);
        transcript=new TextView(activity);transcript.setTextColor(Color.WHITE);transcript.setTextSize(14);content.addView(transcript);
        LinearLayout compose=new LinearLayout(activity);
        EditText message=new EditText(activity);message.setHint("Say something…");message.setSingleLine(true);message.setFilters(new InputFilter[]{new InputFilter.LengthFilter(160)});
        compose.addView(message,new LinearLayout.LayoutParams(0,-2,1));
        Button submit=new Button(activity);submit.setText("Send");submit.setOnClickListener(v->{
            String text=message.getText().toString().trim();
            if(text.isEmpty())return;
            if(text.getBytes(java.nio.charset.StandardCharsets.UTF_8).length>240){Toast.makeText(activity,"Message is too long.",Toast.LENGTH_SHORT).show();return;}
            if(send("social:chat",text))message.setText("");
        });compose.addView(submit);content.addView(compose);
        LinearLayout quick=new LinearLayout(activity);
        for(String text:new String[]{"Hey!","Nice line!","One more?"}){
            Button button=new Button(activity);button.setText(text);button.setOnClickListener(v->send("social:chat",text));quick.addView(button,new LinearLayout.LayoutParams(0,-2,1));
        }content.addView(quick);
        ScrollView scroll=new ScrollView(activity);scroll.addView(content);
        dialog=new AlertDialog.Builder(activity).setTitle("Skate session").setView(scroll).setPositiveButton("Back to skating",null).create();
        dialog.setOnDismissListener(d->{roster=null;transcript=null;dialog=null;});
        dialog.show();renderRoster();renderChat();send("social:sync");
    }
    private void renderChat(){if(transcript!=null)transcript.setText(history.isEmpty()?"Say hello to the session.":android.text.TextUtils.join("\n",history));}
    private void renderRoster(){
        if(roster==null)return;roster.removeAllViews();
        for(int i=0;i<players.length();i++)try{
            JSONObject player=players.getJSONObject(i);int id=player.getInt("id");String name=player.getString("name");boolean blocked=player.optBoolean("blocked");
            Button row=new Button(activity);row.setText(name+(id==self?" (you)":blocked?" (blocked)":""));
            row.setEnabled(id!=self);
            row.setOnClickListener(v->new AlertDialog.Builder(activity).setTitle(name).setItems(new String[]{blocked?"Unblock chat":"Block chat","Report player"},(d,index)->{
                if(index==0)send("social:block",id,!blocked);
                else new AlertDialog.Builder(activity).setTitle("Report reason").setItems(new String[]{"Harassment","Spam","Cheating"},(r,reason)->send("social:report",id,new String[]{"Harassment","Spam","Cheating"}[reason])).show();
            }).show());roster.addView(row);
        }catch(JSONException ignored){}
    }
    void close(){if(dialog!=null)dialog.dismiss();}
}
