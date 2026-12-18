/* Real wait/queue/reduction functions, with a delayed fake IRAF transport. */
#include "main.h"
#include <assert.h>

static gchar *marker, *output, *pending;
static gboolean active, reject_send, cancel_wait, omit_output, reuse;
static gboolean old_plot, ready_command;
static int ready_sent, ready_finished, quits;
static int sent, finished, plots, combined, notices, selected[4], n_selected;
gint flat_ow_check;

static void touch(const gchar *name){
  FILE *fp=fopen(name,"w"); assert(fp); fputs("done\n",fp); fclose(fp);
}
static gboolean finish_task(gpointer unused){
  (void)unused;
  if(!ready_command){
    gchar *count=g_strndup(output,strlen(output)-5);
    gchar *name=g_strconcat(count,"_cnt",NULL);
    FILE *fp=fopen(name,"w"); assert(fp); fputs("1234\n",fp); fclose(fp);
    g_free(name); g_free(count);
  }
  if(marker) touch(marker);
  active=FALSE;
  if(ready_command) ready_finished++; else finished++;
  return G_SOURCE_REMOVE;
}
static gboolean cancel_dialog(gpointer unused){
  (void)unused;
  GList *windows=gtk_window_list_toplevels();
  for(GList *p=windows;p;p=p->next)
    if(GTK_IS_DIALOG(p->data)) gtk_dialog_response(GTK_DIALOG(p->data),GTK_RESPONSE_CANCEL);
  g_list_free(windows);
  return G_SOURCE_REMOVE;
}
gboolean send_xdo(typHLOG *hl, gchar *command){
  gchar **args; gint argc;
  assert(g_shell_parse_argv(command,&argc,&args,NULL));
  if(reject_send){ g_strfreev(args); return FALSE; }
  if(!strcmp(args[1],"type")){
    assert(!active); /* no command may be typed while another task is running */
    g_free(pending); pending=NULL;
    if(g_str_has_prefix(args[4],"splot ")){
      plots++;
    }
    else{
      const gchar *begin=strstr(args[4],"> \""); assert(begin); begin+=3;
      const gchar *end=strchr(begin,'"'); assert(end);
      g_free(marker); marker=g_strndup(begin,end-begin);
      assert(strstr(args[4],"; print (\"hdslog done\""));
      assert(!strstr(args[4],"splot+"));
      pending=g_strdup(args[4]);
    }
  }
  else if(!strcmp(args[1],"key") && pending){
    assert(!active);
    active=TRUE;
    ready_command=g_str_has_prefix(pending,"print (");
    if(ready_command) ready_sent++; else sent++;
    g_free(output); output=g_strdup(hl->file_wait);
    if(!omit_output && !ready_command) touch(output); /* exists BEFORE return */
    g_timeout_add(cancel_wait ? 80 : 30,finish_task,NULL);
    if(cancel_wait) g_timeout_add(10,cancel_dialog,NULL);
    g_free(pending); pending=NULL;
  }
  g_strfreev(args);
  return TRUE;
}
void popup_message(GtkWidget *parent, gchar *icon, gint delay, ...){
  (void)parent; (void)icon; (void)delay; notices++;
}
gboolean popup_dialog(GtkWidget *parent, gchar *icon, ...){
  (void)parent; (void)icon; return !reuse;
}
gint get_xdowin(typHLOG *hl, gchar *title){ (void)hl; (void)title; return 42; }
gint iraf_quit_tk(typHLOG *hl){
  (void)hl; assert(!active); quits++; return old_plot ? 1 : 0;
}
void xdo_error(typHLOG *hl, gint id){ (void)hl; (void)id; assert(FALSE); }
gchar *get_indir(typHLOG *hl){ return g_strdup(hl->wdir); }
gchar *get_setname_long(typHLOG *hl, gint i){ (void)hl; (void)i; return g_strdup("test"); }
void edit_uparm(typHLOG *hl, gchar *key, gchar *type, gchar *value){
  (void)hl; (void)key; (void)type; (void)value;
}
void save_note(typHLOG *hl){ (void)hl; assert(!active); }
int scp_write_remote(typHLOG *hl, gchar *file){ (void)hl; (void)file; return 0; }
void frame_tree_update_ql(typHLOG *hl, gint i){ (void)hl; (void)i; assert(!active); }
void db_check(typHLOG *hl, gint cal){ (void)hl; (void)cal; }
gboolean ow_check(typHLOG *hl, gchar *file){ (void)hl; (void)file; return TRUE; }
gboolean write_dialog(typHLOG *hl, gchar *icon, gchar *type){
  (void)hl; (void)icon; (void)type; return TRUE;
}
void make_flat(typHLOG *hl){
  assert(!active); combined++;
  FILE *fp=fopen(hl->flattmp1,"r"); gint first,second;
  assert(fp && fscanf(fp,"%d%d",&first,&second)==2); fclose(fp);
  assert(first==101 && second==103);
}
static guint fast_timeout(guint interval, GSourceFunc callback, gpointer data){
  return g_timeout_add(interval==1000 ? 5 : interval,callback,data);
}
#define g_timeout_add fast_timeout
#include "batch_wait_under_test.h"
#undef g_timeout_add

#ifndef REPRODUCE_OLD
static void change_selection(GtkTreeModel *model, GtkTreePath *path,
                             GtkTreeIter *iter, gpointer data){
  (void)path;
  typHLOG *hl=data; gint i;
  assert(hl->ql_running && !gtk_widget_get_sensitive(hl->w_box));
  gtk_tree_model_get(model,iter,COLUMN_FRAME_NUMBER,&i,-1);
  selected[n_selected++]=i;
  /* Reentrant launch cannot change the active color or start another job. */
  ql_run_selection(hl,COLOR_B,change_selection,FALSE,FALSE);
  assert(hl->iraf_col==COLOR_R);
  GtkTreeSelection *selection=gtk_tree_view_get_selection(GTK_TREE_VIEW(hl->frame_tree));
  gtk_tree_selection_unselect_all(selection);
  if(cancel_wait) hl->ql_cancelled=TRUE;
}
#endif

int main(int argc, char **argv){
  assert(argc==2); gtk_init(&argc,&argv);
  typHLOG *hl=g_new0(typHLOG,1);
  gchar *dir=g_build_filename(g_get_home_dir(),argv[1],NULL);
  assert(mkdir(dir,0700)==0);
  gchar *results=g_build_filename(dir,"result",NULL); assert(mkdir(results,0700)==0);
  hl->w_top=gtk_window_new(GTK_WINDOW_TOPLEVEL);
  hl->w_box=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
  gtk_container_add(GTK_CONTAINER(hl->w_top),hl->w_box);
  hl->scr_combo=gtk_combo_box_text_new();
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(hl->scr_combo),"auto");
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(hl->scr_combo),"none");
  hl->scr_flag=SCR_AUTO;
  gtk_combo_box_set_active(GTK_COMBO_BOX(hl->scr_combo),SCR_AUTO);
  hl->wdir=g_strdup(dir); hl->sdir=g_strdup(dir); hl->uname=g_strdup("test");
  hl->file_wait=g_build_filename(results,"H101.fits",NULL);
  hl->flattmp1=g_build_filename(dir,"flat-list",NULL);
  hl->flattmp2=g_build_filename(dir,"flat-images",NULL);
  hl->num=2; hl->file_head=FILE_HDSA;
  hl->flag_ap_red[0]=hl->flag_ap_blue[0]=TRUE;
  hl->ap_red[0]=hl->ap_blue[0]="reference";
  hl->qp_r[0].sp_line=hl->qp_b[0].sp_line=5;
  hl->qp_r[0].ge_cnt=hl->qp_b[0].ge_cnt=TRUE;
  hl->combo_flat_red=gtk_combo_box_text_new();
  hl->combo_flat_blue=gtk_combo_box_text_new();
  for(gint i=0;i<NUM_FLAT_EX;i++){
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(hl->combo_flat_red),"flat");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(hl->combo_flat_blue),"flat");
  }
  GtkListStore *store=gtk_list_store_new(NUM_FRAME_COLUMNS,
    G_TYPE_INT,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_BOOLEAN,G_TYPE_BOOLEAN,
    G_TYPE_STRING,G_TYPE_INT,G_TYPE_DOUBLE,G_TYPE_STRING,G_TYPE_STRING,
    G_TYPE_DOUBLE,G_TYPE_DOUBLE,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_DOUBLE,
    G_TYPE_INT,G_TYPE_INT,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_INT,G_TYPE_STRING,
    G_TYPE_DOUBLE,G_TYPE_STRING,G_TYPE_INT,G_TYPE_STRING,GDK_TYPE_RGBA,
    GDK_TYPE_RGBA,GDK_TYPE_RGBA,G_TYPE_INT);
  hl->frame_tree=gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
  for(gint i=0;i<2;i++){
    GtkTreeIter iter; gtk_list_store_append(store,&iter);
    gtk_list_store_set(store,&iter,COLUMN_FRAME_NUMBER,i,-1);
    hl->frame[i].id=g_strdup_printf("HDSA00%06d",101+2*i);
    hl->frame[i].idnum=101+2*i; hl->frame[i].is="NONE";
    hl->frame[i].name="FLAT"; hl->frame[i].bin1=hl->frame[i].bin2=2;
  }
  GtkTreeSelection *selection=gtk_tree_view_get_selection(GTK_TREE_VIEW(hl->frame_tree));
  gtk_tree_selection_set_mode(selection,GTK_SELECTION_MULTIPLE);
  gtk_tree_selection_select_all(selection);
#ifdef REPRODUCE_OLD
  touch(hl->file_wait); active=TRUE;
  assert(wait_for_file(hl,"original wait") && active);
  g_print("REPRODUCED: output exists, wait returns while IRAF is still active\n");
#else
  old_plot=!strcmp(argv[1],"old-plot") || !strcmp(argv[1],"old-plot-cancel");
  if(!strcmp(argv[1],"old-plot-cancel")){
    cancel_wait=TRUE;
    ql_run_selection(hl,COLOR_R,ql_obj_foreach,FALSE,TRUE);
    while(active) g_main_context_iteration(NULL,TRUE);
    assert(hl->ql_cancelled && !sent && !plots && ready_sent==1);
  }
  else if(!strcmp(argv[1],"snapshot") || !strcmp(argv[1],"queue-cancel")){
    cancel_wait=!strcmp(argv[1],"queue-cancel");
    ql_run_selection(hl,COLOR_R,change_selection,FALSE,FALSE);
    assert(n_selected==(cancel_wait ? 1 : 2)); assert(selected[0]==0);
    if(!cancel_wait) assert(selected[1]==1);
  }
  else if(!strcmp(argv[1],"cancel") || !strcmp(argv[1],"missing") || !strcmp(argv[1],"send-failure")){
    cancel_wait=!strcmp(argv[1],"cancel"); omit_output=!strcmp(argv[1],"missing");
    reject_send=!strcmp(argv[1],"send-failure");
    assert(!send_iraf_and_wait(hl,"xdotool type --window 42 'hdsql 101 batch- splot-'","waiting"));
    assert(hl->ql_cancelled);
    while(active) g_main_context_iteration(NULL,TRUE);
    if(omit_output) assert(notices==1);
  }
  else if(!strcmp(argv[1],"empty")){
    gtk_tree_selection_unselect_all(selection);
    ql_run_selection(hl,COLOR_R,ql_flat_foreach,TRUE,FALSE);
    assert(!sent && !combined);
  }
  else{
    gboolean flat=!strcmp(argv[1],"flat");
    gint color=!strcmp(argv[1],"blue") ? COLOR_B : COLOR_R;
    reuse=!strcmp(argv[1],"reuse");
    if(reuse){
      touch(hl->file_wait);
      gchar *f=g_build_filename(results,"H103.fits",NULL);touch(f);g_free(f);
    }
    ql_run_selection(hl,color,flat ? ql_flat_foreach : ql_obj_foreach,flat,!flat);
    assert(!active && !hl->ql_cancelled);
    assert(sent==(reuse ? 0 : 2) && finished==sent);
    assert(plots==(flat ? 0 : 1)); assert(combined==(flat ? 1 : 0));
    if(!flat && !reuse){
      assert(hl->frame[0].note.cnt==1234 && hl->frame[1].note.cnt==1234);
      if(color==COLOR_B) assert(hl->frame[0].qlb && hl->frame[1].qlb);
      else assert(hl->frame[0].qlr && hl->frame[1].qlr);
    }
    assert(quits==1);
    if(old_plot) assert(ready_sent==1 && ready_finished==1);
  }
  assert(!hl->ql_running && gtk_widget_get_sensitive(hl->w_box));
  assert(gtk_combo_box_get_active(GTK_COMBO_BOX(hl->scr_combo))==SCR_AUTO);
  g_print("PASS %s\n",argv[1]);
  if(marker) unlink(marker);
#endif
  return 0;
}
