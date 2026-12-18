#include "main.h"
#include <assert.h>

static int calls, syncs, sends, notices;
static const char *scenario;
static gchar *last_message, *old_temp;

void popup_message(GtkWidget *parent, gchar *icon, gint delay, ...){
  va_list args; (void)parent; (void)icon;
  va_start(args,delay);
  g_free(last_message); last_message=g_strdup(va_arg(args,const gchar *));
  va_end(args); notices++;
}
gboolean send_xdo(typHLOG *hl, gchar *command){
  (void)hl; (void)command; sends++; return TRUE;
}
#ifndef LIVE_XDO
GdkDisplay *__wrap_gdk_display_get_default(void){ return (GdkDisplay *)1; }
void __wrap_gdk_display_sync(GdkDisplay *display){ assert(display); syncs++; }
gboolean __wrap_g_spawn_sync(const gchar *cwd, gchar **argv, gchar **env,
  GSpawnFlags flags, GSpawnChildSetupFunc setup, gpointer data,
  gchar **output, gchar **errors, gint *status, GError **error){
  (void)cwd; (void)env; (void)setup; (void)data;
  assert(flags==G_SPAWN_SEARCH_PATH && !strcmp(argv[0],"xdotool"));
  assert(!strcmp(argv[1],"search") && !strcmp(argv[4],"--name"));
  assert(argv[5] && argv[6]==NULL); calls++;
  *status=0; *errors=g_strdup(""); *output=g_strdup("4242\n");
  if(!strcmp(scenario,"literal")){
    assert(g_regex_match_simple(argv[5],"HDS_IRAF_taji[1]",0,0));
    assert(!g_regex_match_simple(argv[5],"HDS_IRAF_taji1",0,0));
    assert(!g_regex_match_simple(argv[5],"other_HDS_IRAF_taji[1]",0,0));
  }
  if((!strcmp(scenario,"transient") && calls==1) || !strcmp(scenario,"persistent")){
    g_free(*errors); *errors=g_strdup("X Error of failed request: BadWindow (invalid Window parameter)\n");
    g_free(*output); *output=g_strdup("9999\n"); /* incomplete, untrusted search */
    *status=1<<8;
  }
  else if(!strcmp(scenario,"absent")){
    g_free(*output); *output=g_strdup(""); *status=1<<8;
  }
  else if(!strcmp(scenario,"duplicate")){
    g_free(*output); *output=g_strdup("4242\n5151\n");
  }
  else if(!strcmp(scenario,"invalid")){
    g_free(*output); *output=g_strdup("not-an-id\n");
  }
  else if(!strcmp(scenario,"diagnostic")){
    g_free(*errors); *errors=g_strdup("Error: Cannot open display\n"); *status=1<<8;
  }
  else if(!strcmp(scenario,"partial")){
    *status=1<<8;
  }
  else if(!strcmp(scenario,"spawn")){
    g_set_error_literal(error,G_SPAWN_ERROR,G_SPAWN_ERROR_NOENT,"xdotool not installed");
    return FALSE;
  }
  return TRUE;
}
int __wrap_system(const char *command){
  (void)command; calls++;
  FILE *fp=fopen(old_temp,"w"); assert(fp); fputs("4242\n",fp); fclose(fp);
  return 1<<8; /* old code maps a failed/partial search to no terminal */
}
gchar *fgets_new(FILE *fp){
  gchar buffer[128]; return fgets(buffer,sizeof(buffer),fp) ? g_strdup(buffer) : NULL;
}
#endif

#include "window_search_under_test.h"

int main(int argc, char **argv){
  typHLOG *hl=g_new0(typHLOG,1); assert(argc==2); scenario=argv[1];
#ifdef LIVE_XDO
  gtk_init(&argc,&argv);
  GtkWidget *window=gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(window),"HDS_IRAF_search_test");
  gtk_widget_show(window);
  gint id=get_xdowin(hl,"HDS_IRAF_search_test"); assert(id>0);
  for(int i=0;i<30;i++){
    GtkWidget *popup=gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(popup),"unrelated transient dialog");
    gtk_widget_show(popup); gtk_widget_destroy(popup);
    assert(get_xdowin(hl,"HDS_IRAF_search_test")==id);
  }
  GtkWidget *second=gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(second),"HDS_IRAF_search_test");
  gtk_widget_show(second);
  assert(get_xdowin(hl,"HDS_IRAF_search_test")==-2);
  gtk_widget_destroy(second);
  assert(get_xdowin(hl,"HDS_IRAF_search_test")==id);
  gtk_widget_hide(window);
  assert(get_xdowin(hl,"HDS_IRAF_search_test")==0);
  gtk_window_set_title(GTK_WINDOW(window),"Irafterm");
  gtk_widget_show(window);
  assert(get_xdowin(hl,"irafterm")==id); /* xdotool's case-insensitive name search */
  gtk_widget_destroy(window);
  g_print("PASS live X11 search: visible, duplicate, hidden, and 30 dialog destructions\n");
#elif defined(REPRODUCE_OLD)
  old_temp=g_build_filename(g_get_home_dir(),"window-search.tmp",NULL);
  hl->xdotmp=old_temp;
  assert(get_xdowin(hl,"HDS_IRAF_taji")==0 && calls==1);
  g_print("REPRODUCED: failed search with partial result is reported as no terminal\n");
#else
  if(!strcmp(scenario,"persistent")){
    assert(iraf_quit_tk(hl)==XDO_SEARCH_ERROR);
    assert(calls==3 && syncs==3 && !sends && notices==1);
    assert(strstr(last_message,"Could not search"));
  }
  else{
    gint result=get_xdowin(hl,!strcmp(scenario,"literal") ? "HDS_IRAF_taji[1]" : "HDS_IRAF_taji");
    if(!strcmp(scenario,"absent")) assert(result==0);
    else if(!strcmp(scenario,"duplicate")) assert(result==-2);
    else if(!strcmp(scenario,"invalid") || !strcmp(scenario,"spawn") ||
            !strcmp(scenario,"diagnostic") || !strcmp(scenario,"partial")) assert(result==XDO_SEARCH_ERROR);
    else assert(result==4242);
    assert(calls==(!strcmp(scenario,"transient") ? 2 : 1));
    assert(syncs==calls);
  }
  g_print("PASS %s\n",scenario);
#endif
  return 0;
}
