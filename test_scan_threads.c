/* Included scanner functions are extracted verbatim from the working source. */
#include "main.h"
#include "configfile.h"
#include <assert.h>

static GThread *ui_thread;
static int updates, date_changes, ql_changes, callbacks;
static typHLOG *live;
static gboolean edit_note;
gboolean debug_flg=FALSE, e_init_flag=FALSE, upd0=TRUE;

static void on_ui(void){ assert(g_thread_self()==ui_thread); }

void __real_gtk_entry_set_text(GtkEntry *, const gchar *);
void __wrap_gtk_entry_set_text(GtkEntry *entry, const gchar *text){
  on_ui(); date_changes++;
  __real_gtk_entry_set_text(entry, text);
}
void __real_gtk_label_set_markup(GtkLabel *, const gchar *);
void __wrap_gtk_label_set_markup(GtkLabel *label, const gchar *text){
  on_ui(); __real_gtk_label_set_markup(label, text);
}
GtkTreeModel *__real_gtk_tree_view_get_model(GtkTreeView *);
GtkTreeModel *__wrap_gtk_tree_view_get_model(GtkTreeView *tree){
  on_ui(); return __real_gtk_tree_view_get_model(tree);
}
void __real_gtk_widget_set_sensitive(GtkWidget *, gboolean);
void __wrap_gtk_widget_set_sensitive(GtkWidget *widget, gboolean sensitive){
  on_ui(); __real_gtk_widget_set_sensitive(widget, sensitive);
}

gboolean my_main_iteration(gboolean block){
  on_ui(); return g_main_context_iteration(NULL, block);
}
void frame_tree_select_last(typHLOG *hl){ (void)hl; on_ui(); }
void frame_tree_update_ql(typHLOG *hl, gint i){
  (void)hl; (void)i; on_ui(); ql_changes++;
}
#ifdef TEST_GRLOG
void update_frame_tree(typHLOG *hl, gboolean force){
  (void)hl; (void)force; on_ui(); updates++;
}
void iraf_flat_auto(typHLOG *hl){ (void)hl; on_ui(); }
void iraf_thar_obj(typHLOG *hl, gint i, glong id){
  (void)hl; (void)i; (void)id; on_ui();
}
void iraf_obj(typHLOG *hl, gint i, glong id){
  (void)hl; (void)i; (void)id; on_ui();
}
#else
void update_frame_tree(typHLOG *hl){ (void)hl; on_ui(); updates++; }
#endif

static gint printdir(typHLOG *);
static gboolean start_scan_command(gpointer);
static void remove_lock(typHLOG *);
#include "scan_functions.h"

#ifndef TEST_GRLOG
static gboolean resume_scan(gpointer data){
  ((typHLOG *)data)->ql_running=FALSE;
  return G_SOURCE_REMOVE;
}
static gboolean scan_completed(gpointer loop){
  if(!updates) return G_SOURCE_CONTINUE;
  g_main_loop_quit(loop);
  return G_SOURCE_REMOVE;
}
#endif

static gboolean during_scan(gpointer unused){
  (void)unused;
  on_ui(); callbacks++;
  assert(live->scloop);
  assert(!gtk_widget_get_sensitive(live->w_box));
  assert(scan_blocks_close(NULL, NULL, live));
  assert(!start_scan_command(live));
  if(edit_note){
    g_free(live->frame[0].note.txt);
    live->frame[0].note.txt=g_strdup("edited during scan");
    live->frame[0].note.cnt=4321;
  }
  return G_SOURCE_REMOVE;
}

static void fixture(const char *path){
  fitsfile *fp;
  int status=0;
  long one=1, two=2;
  double number=1.0;
#ifdef TEST_GRLOG
  const char *id="GRA00000101";
#else
  const char *id="HDSA00153351";
#endif
  const char *keys[]={"OBJECT", "OBSERVER", "PROP-ID", "DATE-OBS", "HST-STR",
    "FILTER01", "FILTER02", "H_CROSSD", "H_I2POS", "IMR-TYPE", "ADC-TYPE",
    "DATA-TYP", "JST-STR", "UT-STR", "G_OBSMOD"};
  const char *values[]={"Test star", "Test observer", "Test proposal", "2021-11-28",
    "22:13:00", "FREE", "FREE", "BLUE", "NONE", "NONE", "NONE", "OBJECT",
    "22:13:00", "13:13:00", "NONE"};
  const char *floats[]={"EXPTIME", "SECZ", "SLT-WID", "SLT-LEN", "H_CROTAN",
    "H_EROTAN", "H_FOCUS", "SLT-PA", "MJD-STR", "SECZ-STR", "SECZ-END"};
  fits_create_file(&fp, path, &status);
  fits_create_img(fp, BYTE_IMG, 0, NULL, &status);
  fits_update_key(fp, TSTRING, "FRAMEID", (void *)id, NULL, &status);
  for(guint i=0; i<G_N_ELEMENTS(keys); i++)
    fits_update_key(fp, TSTRING, keys[i], (void *)values[i], NULL, &status);
  for(guint i=0; i<G_N_ELEMENTS(floats); i++)
    fits_update_key(fp, TDOUBLE, floats[i], &number, NULL, &status);
  fits_update_key(fp, TLONG, "DET-ID", &one, NULL, &status);
  fits_update_key(fp, TLONG, "BIN-FCT1", &two, NULL, &status);
  fits_update_key(fp, TLONG, "BIN-FCT2", &two, NULL, &status);
  one=0;
  fits_update_key(fp, TLONG, "H_ISUNIT", &one, NULL, &status);
  fits_close_file(fp, &status);
  assert(!status);
}

int main(int argc, char **argv){
  typHLOG *hl=g_new0(typHLOG,1);
  gchar *directory, *raw, *cwd, *after;
  gboolean empty, missing, summit, early, invalid;
  int repeats;
  assert(argc==2);
  gtk_init(&argc,&argv);
  ui_thread=g_thread_self(); live=hl;
  empty=!strcmp(argv[1],"empty") || !strcmp(argv[1],"early");
  early=!strcmp(argv[1],"early");
  missing=!strcmp(argv[1],"missing");
  invalid=!strcmp(argv[1],"bad-header") || !strcmp(argv[1],"bad-file");
  summit=!strcmp(argv[1],"summit");
  edit_note=!strcmp(argv[1],"preserve");
  repeats=empty ? 100 : 1;
  directory=g_build_filename(g_get_home_dir(),argv[1],NULL);
  assert(mkdir(directory,0700)==0);
  cwd=g_get_current_dir();
  hl->w_top=gtk_window_new(GTK_WINDOW_TOPLEVEL);
  hl->w_box=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
  gtk_container_add(GTK_CONTAINER(hl->w_top),hl->w_box);
  hl->w_status=gtk_label_new("");
  hl->fr_e=gtk_entry_new();
  gtk_box_pack_start(GTK_BOX(hl->w_box),hl->w_status,FALSE,FALSE,0);
  gtk_box_pack_start(GTK_BOX(hl->w_box),hl->fr_e,FALSE,FALSE,0);
  hl->frame_tree=gtk_tree_view_new();
  gtk_box_pack_start(GTK_BOX(hl->w_box),hl->frame_tree,TRUE,TRUE,0);
  hl->wdir=g_strdup(directory);
  hl->uname=g_strdup_printf("scan-test-%d",getpid());
  hl->fr_year=hl->buf_year=2000;
  hl->fr_month=hl->buf_month=1;
  hl->fr_day=hl->buf_day=1;
  hl->upd_flag=summit;
  hl->seek_time=1;
  hl->to_time=time(NULL)+10;
  hl->scr_flag=SCR_NONE;
  for(int i=0;i<MAX_FRAME;i++) hl->frame[i].note.cnt=-1;
#ifdef TEST_GRLOG
  hl->ddir=missing ? g_build_filename(directory,"missing",NULL) : g_strdup(directory);
  hl->last_frame_id=g_strdup("New");
  raw=g_build_filename(directory,"GRA00000101.fits",NULL);
#else
  hl->data_dir=missing ? g_build_filename(directory,"missing",NULL) : g_strdup(directory);
  raw=g_build_filename(directory,"HDSA00153351.fits",NULL);
#endif
  if(edit_note){
    hl->num=hl->num_old=1;
    hl->frame[0].id=g_strdup("old frame");
    hl->frame[0].idnum=50;
    hl->frame[0].note.txt=g_strdup("original note");
    hl->frame[0].qlr=TRUE;
#ifdef TEST_GRLOG
    hl->frame[0].qlr=QLR_DONE;
#endif
  }
  if(!empty && !missing) fixture(raw);
  if(!strcmp(argv[1],"bad-header")){
    fitsfile *fp; int status=0;
    fits_open_file(&fp,raw,READWRITE,&status);
    fits_delete_key(fp,"FRAMEID",&status);
    fits_close_file(fp,&status); assert(!status);
  }
  if(!strcmp(argv[1],"bad-file")){
    FILE *fp=fopen(raw,"w"); assert(fp);
    fputs("incomplete input",fp); fclose(fp);
  }
#ifdef TEST_GRLOG
  if(!empty && !missing){
    gchar *reduced=g_build_filename(directory,"G00000101ocs_ecfw_1d.fits",NULL);
    FILE *fp=fopen(reduced,"w"); assert(fp); fclose(fp); g_free(reduced);
  }
#endif
  if(early){
    hl->scloop=g_main_loop_new(NULL,FALSE);
    GThread *worker=g_thread_new("early-finish",thread_scan_command,hl);
    g_thread_join(worker); /* completion is queued before run(), deterministically */
    g_main_loop_run(hl->scloop);
    g_main_loop_unref(hl->scloop); hl->scloop=NULL;
  }
  gboolean deferred=!strcmp(argv[1],"deferred");
#ifndef TEST_GRLOG
  if(deferred){
    GMainLoop *loop=g_main_loop_new(NULL,FALSE);
    hl->ql_running=TRUE;
    g_timeout_add(1,start_scan_command,hl);
    g_timeout_add(20,resume_scan,hl);
    g_timeout_add(1,scan_completed,loop);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
    assert(!hl->scloop && !hl->scthread && !hl->ql_running);
  }
  else
#endif
  for(int i=0;i<repeats;i++){
    g_idle_add_full(G_PRIORITY_HIGH,during_scan,NULL,NULL);
    start_scan_command(hl);
    assert(!hl->scloop && !hl->scthread);
    assert(gtk_widget_get_sensitive(hl->w_box));
    assert(!scan_blocks_close(NULL,NULL,hl));
    assert(!hl->lock_flag);
  }
  assert(callbacks==(deferred ? 0 : repeats) && updates==repeats);
  assert(hl->num==(empty || missing || invalid ? 0 : edit_note ? 2 : 1));
  if(!empty && !missing && !invalid){
    assert(date_changes==(edit_note ? 0 : 1));
    if(!summit && !edit_note) assert(hl->fr_year==2021 && hl->fr_month==11);
  }
  if(edit_note){
    assert(!strcmp(hl->frame[0].note.txt,"edited during scan"));
    assert(hl->frame[0].note.cnt==4321);
  }
#ifdef TEST_GRLOG
  if(!empty && !missing && !invalid) assert(ql_changes==1);
  if(!empty && !missing && !invalid) assert(!strcmp(hl->last_frame_id,"GRA00000101"));
#endif
  after=g_get_current_dir(); assert(!strcmp(cwd,after));
  assert(fcntl(STDIN_FILENO,F_GETFD)!=-1);
  gtk_widget_destroy(hl->w_top);
  g_print("PASS %s: UI thread, completion, data and cwd checks\n",argv[1]);
  return 0;
}
