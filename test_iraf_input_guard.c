#include "main.h"
#include <assert.h>

static gint graphics_id, response;
static guint dialogs, notices, key_sends, commands;

gint get_xdowin(typHLOG *hl, gchar *name){
  (void)hl;
  assert(!strcmp(name, "irafterm"));
  return graphics_id;
}

gboolean send_xdo(typHLOG *hl, gchar *command){
  (void)hl;
  (void)command;
  key_sends++;
  return TRUE;
}

void popup_message(GtkWidget *parent, gchar *icon, gint delay, ...){
  (void)parent; (void)icon; (void)delay;
  notices++;
}

/* Use the production dialog and GTK's real nested event loop. */
GtkWidget *gtkut_label_new(gchar *text){ return gtk_label_new(text); }
GtkWidget *gtkut_hbox_new(gboolean homogeneous, gint spacing){
  GtkWidget *box=gtk_box_new(GTK_ORIENTATION_HORIZONTAL, spacing);
  gtk_box_set_homogeneous(GTK_BOX(box), homogeneous);
  return box;
}
GtkWidget *gtkut_vbox_new(gboolean homogeneous, gint spacing){
  GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing);
  gtk_box_set_homogeneous(GTK_BOX(box), homogeneous);
  return box;
}

#include "iraf_input_guard_under_test.h"

static gboolean answer_dialog(gpointer unused){
  GList *windows=gtk_window_list_toplevels();
  gboolean answered=FALSE;
  (void)unused;
  for(GList *item=windows; item; item=item->next){
    if(GTK_IS_DIALOG(item->data) && gtk_widget_get_visible(item->data)){
      GtkDialog *dialog=GTK_DIALOG(item->data);
      assert(gtk_window_get_default_widget(GTK_WINDOW(dialog)) ==
             gtk_dialog_get_widget_for_response(dialog, GTK_RESPONSE_NO));
      dialogs++;
      gtk_dialog_response(dialog, response);
      answered=TRUE;
      break;
    }
  }
  g_list_free(windows);
  return !answered;
}

int main(int argc, char **argv){
  typHLOG *hl=g_new0(typHLOG, 1);
  gint expected;
  assert(argc==2);
  gtk_init(&argc, &argv);
  hl->w_top=gtk_window_new(GTK_WINDOW_TOPLEVEL);
  graphics_id=4242;
  response=GTK_RESPONSE_YES;
  expected=1;
  if(!strcmp(argv[1], "no-graphics")){ graphics_id=0; expected=0; }
  else if(!strcmp(argv[1], "multiple-graphics")){ graphics_id=-2; expected=-2; }
  else if(!strcmp(argv[1], "not-ready")){ response=GTK_RESPONSE_NO; expected=-1; }
  else if(!strcmp(argv[1], "close-dialog")){ response=GTK_RESPONSE_DELETE_EVENT; expected=-1; }
  else assert(!strcmp(argv[1], "ready"));
  if(graphics_id>0) g_timeout_add(10, answer_dialog, NULL);
  gint result=iraf_quit_tk(hl);
  /* Every production caller uses this same negative-result guard. */
  if(result>=0) commands++;
  assert(result==expected);
  assert(key_sends==0);
  assert(commands==(expected>=0 ? 1u : 0u));
  assert(dialogs==(graphics_id>0 ? 1u : 0u));
  assert(notices==(graphics_id<0 ? 1u : 0u));
  gtk_widget_destroy(hl->w_top);
  g_free(hl);
  g_print("PASS %s: no automatic keys; commands %s\n", argv[1],
          commands ? "allowed" : "blocked");
  return 0;
}
