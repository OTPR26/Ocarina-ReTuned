// SPDX-License-Identifier: GPL-2.0-or-later
package org.triaevum.android;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.os.*;
import android.provider.OpenableColumns;
import java.io.*;
import java.util.*;

/** Available before gameplay; file replacement never happens in a running guest session. */
public final class SaveFilesActivity extends Activity {
    private static final int IMPORT=4620,EXPORT=4621,FOLDER=4622;
    private boolean busy;
    @Override public void onCreate(Bundle state){
        super.onCreate(state);
        if(state!=null)return;
        String action=getIntent().getStringExtra("action");
        if("import".equals(action)){
            picker(new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_ALLOW_MULTIPLE,true),IMPORT);
        }else if("export".equals(action)){
            picker(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("application/zip")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE,"Ocarina-ReTuned-Saves.zip"),EXPORT);
        }else if("folder".equals(action)){
            picker(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE).putExtra(Intent.EXTRA_LOCAL_ONLY,true)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION|
                    Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION|Intent.FLAG_GRANT_PREFIX_URI_PERMISSION),FOLDER);
        }else{
            manage();
        }
    }

    private void manage(){
        Uri tree=SaveFiles.folder(this);
        if(tree==null){
            new AlertDialog.Builder(this).setTitle("Save files")
                .setItems(new String[]{"Import saves","Export saves","Choose shared folder"},
                    (dialog,index)->SaveFiles.open(this,new String[]{"import","export","folder"}[index]))
                .setOnDismissListener(dialog->finish()).show();
            return;
        }
        new AlertDialog.Builder(this).setTitle(SaveFiles.paused(this)?"Save sync paused":"Shared saves")
            .setItems(new String[]{"Copy ReTuned saves to folder","Copy folder saves to ReTuned","Stop sharing saves"},
                (dialog,index)->{
                    if(index<2)confirm(tree,index==0);
                    else new AlertDialog.Builder(this).setTitle("Stop sharing saves?")
                        .setMessage("ReTuned will use its own saves. Files in the shared folder stay where they are.")
                        .setNegativeButton("Cancel",null)
                        .setPositiveButton("Stop sharing",(d,w)->work("Disconnecting…",()->{
                            if(!SaveFiles.prefs(this).edit().remove("tree").remove("baseline").remove("sync-paused").commit())
                                throw new IOException("Could not disconnect folder");
                            SaveFiles.status("Using ReTuned saves.");
                        })).setOnDismissListener(d->{if(!busy)finish();}).show();
                }).setOnCancelListener(d->finish()).setNegativeButton("Back",(d,w)->finish()).show();
    }

    private void confirm(Uri tree,boolean app){
        new AlertDialog.Builder(this).setTitle(app?"Replace matching saves in the folder?":"Replace matching saves in ReTuned?")
            .setMessage("Both copies will be backed up first. Other files stay untouched.")
            .setNegativeButton("Cancel",null)
            .setPositiveButton(app?"Copy to folder":"Copy to ReTuned",(d,w)->work("Syncing…",()->SaveFiles.useFolder(this,tree,app)))
            .setOnDismissListener(d->{if(!busy)finish();}).show();
    }

    private interface Task {void run()throws Exception;}
    private void work(String status,Task task){
        busy=true;
        SaveFiles.status(status);
        SaveFiles.WORK.execute(()->{
            try{task.run();}
            catch(Exception e){SaveFiles.status("Save operation failed: "+SaveFiles.message(e));}
            finally{runOnUiThread(()->{busy=false;if(!isDestroyed()&&!isFinishing()&&!awaitingChoice)finish();});}
        });
    }
    private boolean awaitingChoice;
    private void picker(Intent intent,int request){try{startActivityForResult(intent,request);}catch(Exception e){SaveFiles.status("Could not open the file picker: "+SaveFiles.message(e));finish();}}
    private String name(Uri uri)throws IOException {
        try(Cursor c=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)){if(c!=null&&c.moveToFirst()&&!c.isNull(0))return c.getString(0);}throw new IOException("Cannot read selected filename");
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);if(result!=RESULT_OK||data==null){SaveFiles.status("Selection cancelled. Saves are unchanged.");finish();return;}
        if(request==IMPORT){
            List<Uri> uris=new ArrayList<>();if(data.getClipData()!=null){for(int i=0;i<data.getClipData().getItemCount();i++)uris.add(data.getClipData().getItemAt(i).getUri());}else if(data.getData()!=null)uris.add(data.getData());
            work("Reading selected saves...",()->{
                if(uris.isEmpty()||uris.size()>7)throw new IOException("Select up to seven save files, or one ZIP");Map<String,byte[]> files=new TreeMap<>();
                for(Uri uri:uris){String name=name(uri);try(InputStream in=getContentResolver().openInputStream(uri)){
                    if(name.toLowerCase(Locale.ROOT).endsWith(".zip")){if(uris.size()!=1)throw new IOException("Select one ZIP without other files");files.putAll(SaveFilesCore.readZip(in));}
                    else SaveFilesCore.add(files,name,SaveFilesCore.read(in,Math.max(0,SaveFilesCore.size(name))));
                }}
                awaitingChoice=true;runOnUiThread(()->new AlertDialog.Builder(this).setOnDismissListener(d->{if(!busy)finish();}).setTitle("Import "+files.size()+" save files?").setMessage("Matching app saves will be replaced. Other slots are kept, and the previous save folder is retained as a local recovery copy.")
                    .setNegativeButton("Cancel",(d,w)->SaveFiles.status("Import cancelled. Saves are unchanged."))
                    .setPositiveButton("Import",(d,w)->{awaitingChoice=false;work("Importing saves...",()->{SaveFilesCore.install(SaveFiles.root(this),files);SaveFiles.status("Saves imported.");SaveFiles.committed(this);});}).show());
            });
        }else if(request==EXPORT&&data.getData()!=null){Uri uri=data.getData();work("Exporting saves...",()->{Map<String,byte[]> files=SaveFilesCore.local(SaveFiles.root(this));if(files.isEmpty())throw new IOException("No in-game saves to export yet");try(OutputStream out=getContentResolver().openOutputStream(uri,"wt")){if(out==null)throw new IOException("Cannot write selected ZIP");SaveFilesCore.writeZip(files,out);}SaveFiles.status("Save ZIP exported. It contains ordinary in-game save files.");});
        }else if(request==FOLDER&&data.getData()!=null){Uri tree=data.getData();
            try{int flags=data.getFlags()&(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION);if(flags!=(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION))throw new IOException("Choose a writable local folder");getContentResolver().takePersistableUriPermission(tree,flags);}catch(Exception e){SaveFiles.status("Could not retain folder permission: "+SaveFiles.message(e));finish();return;}
            work("Checking the selected folder...",()->{SaveDocumentStore store=new SaveDocumentStore(this,tree);store.probe();Map<String,byte[]> remote=store.read(),local=SaveFilesCore.local(SaveFiles.root(this));
                if(remote.isEmpty()||SaveFilesCore.digest(remote).equals(SaveFilesCore.digest(local))){SaveFiles.useFolder(this,tree,true);return;}
                awaitingChoice=true;
                runOnUiThread(()->{
                    busy=false;
                    new AlertDialog.Builder(this).setTitle("This folder already has saves")
                        .setItems(new String[]{"Copy ReTuned saves to folder","Copy folder saves to ReTuned"},
                            (dialog,index)->{awaitingChoice=false;confirm(tree,index==0);})
                        .setNegativeButton("Cancel",(dialog,which)->finish())
                        .setOnCancelListener(dialog->finish()).show();
                });
            });
        }
    }
    @Override public void onBackPressed(){if(!busy)super.onBackPressed();}
}
