#include "glib-object.h"
#include "terminal.h"
#include <gtk/gtk.h>
#include <stdint.h>

// General events

typedef struct {
    uint32_t id;
} GeneralEvent;

_Static_assert(sizeof(GeneralEvent) == 4, "wrong GeneralEvent align");

static const uint32_t destroy = 1, motion_enter = 2, motion_leave = 3, keyboard_enter = 4, keyboard_leave = 5;

static gboolean write_general(GtkWidget *widget, gpointer data) {
    char command_type = 'g';
    GeneralEvent e = {
        .id = *(uint32_t *)data,
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    pipe_event_flush();
    return TRUE;
}

// Configure event

typedef struct {
    uint16_t width, height;
    uint16_t inner_width, inner_height;
} ConfigureEvent;

_Static_assert(sizeof(ConfigureEvent) == 8, "wrong ConfigureEvent align");

static void write_configure_event_once(ConfigureEvent *e) {
    static gint width = 0, height = 0, inner_width = 0, inner_height = 0;
    if (e->width == width && e->height == height && e->inner_width == inner_width && e->inner_height == inner_height) {
        return;
    }
    width = e->width;
    height = e->height;
    inner_width = e->inner_width;
    inner_height = e->inner_height;
    char command_type = 'f';
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(e, sizeof *e);
    pipe_event_flush();
}

static int idle_count = 0;

static void on_configure_event(gpointer data) {
    GtkWidget *inner_size_widget = data;
    int inner_width = gtk_widget_get_width(inner_size_widget);
    int inner_height = gtk_widget_get_height(inner_size_widget);
    if (inner_width == 0 && inner_height == 0) {
        return;
    }
    gint width, height;
    gtk_window_get_default_size(GTK_WINDOW(top), &width, &height);
    ConfigureEvent e = {
        .width = width,
        .height = height,
        .inner_width = inner_width,
        .inner_height = inner_height,
    };
    write_configure_event_once(&e);
}

static gboolean idle_func(gpointer data) {
    idle_count--;
    if (idle_count > 0) {
        return G_SOURCE_CONTINUE;
    }
    on_configure_event(data);
    return G_SOURCE_REMOVE;
}

static void size_notify(GObject *self, GParamSpec *pspec, gpointer data) {
    if (idle_count <= 0) {
        g_idle_add(idle_func, data);
    }
    idle_count++;
}

static void adjustment_notify(GtkAdjustment *self, gpointer data) {
    if (idle_count <= 0) {
        g_idle_add(idle_func, data);
    }
    idle_count++;
}

// Keyboard events

typedef struct {
    uint32_t unicode;
    uint8_t shift;
    uint8_t control;
    uint8_t alt;
    uint8_t meta;
} KeyboardEvent;

_Static_assert(sizeof(KeyboardEvent) == 8, "wrong KeyboardEvent align");

static gboolean key_pressed(GtkEventControllerKey *self, guint keyval, guint keycode, GdkModifierType state,
                            gpointer data) {
    char command_type = 'k';
    KeyboardEvent e = {
        .unicode = gdk_keyval_to_unicode(keyval),
        .shift = state & GDK_SHIFT_MASK ? 1 : 0,
        .control = state & GDK_CONTROL_MASK ? 1 : 0,
        .alt = state & GDK_ALT_MASK ? 1 : 0,
        .meta = state & GDK_META_MASK ? 1 : 0,
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    const char *name = gdk_keyval_name(keyval);
    pipe_event_write_string(name);
    pipe_event_flush();
    return TRUE;
}

// Mouse events

typedef struct {
    uint8_t type;
    uint8_t button;
    uint16_t x, y;
} ButtonEvent;

_Static_assert(sizeof(ButtonEvent) == 6, "wrong ButtonEvent align");

static int buttonType(int n_press) {
    switch (n_press) {
    case 1:
        return 4;
    case 2:
        return 5;
    case 3:
        return 6;
    default:
        return 7;
    }
}

static guint32 prev_button_time = 0;
static GdkEventType prev_button_type = 0;

static void button_pressed(GtkGestureClick *self, gint n_press, gdouble x, gdouble y, gpointer data) {
    GdkEvent *event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(self));
    if (gdk_event_get_time(event) == prev_button_time && gdk_event_get_event_type(event) == prev_button_type) {
        return;
    }
    prev_button_time = gdk_event_get_time(event);
    prev_button_type = gdk_event_get_event_type(event);
    char command_type = 'b';
    ButtonEvent e = {
        .type = buttonType(n_press),
        .button = gdk_button_event_get_button(event),
        .x = (int16_t)lrint(x),
        .y = (int16_t)lrint(y),
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    pipe_event_flush();
}

static void button_released(GtkGestureClick *self, gint n_press, gdouble x, gdouble y, gpointer data) {
    GdkEvent *event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(self));
    if (gdk_event_get_time(event) == prev_button_time && gdk_event_get_event_type(event) == prev_button_type) {
        return;
    }
    prev_button_time = gdk_event_get_time(event);
    prev_button_type = gdk_event_get_event_type(event);
    char command_type = 'b';
    ButtonEvent e = {
        .type = 7,
        .button = gdk_button_event_get_button(event),
        .x = (int16_t)lrint(x),
        .y = (int16_t)lrint(y),
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    pipe_event_flush();
    layout_main_grab_focus();
}

typedef struct {
    uint16_t x, y;
    uint8_t shift;
    uint8_t control;
    uint8_t alt;
    uint8_t meta;
} MotionEvent;

_Static_assert(sizeof(MotionEvent) == 8, "wrong MotionEvent align");

static void motion_notify(GtkEventControllerMotion *self, gdouble x, gdouble y, gpointer data) {
    GdkEvent *event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(self));
    if (gdk_event_get_time(event) == prev_button_time && gdk_event_get_event_type(event) == prev_button_type) {
        return;
    }
    prev_button_time = gdk_event_get_time(event);
    prev_button_type = gdk_event_get_event_type(event);
    char command_type = 'm';
    GdkModifierType state = gdk_event_get_modifier_state(event);
    MotionEvent e = {
        .x = (int16_t)lrint(x),
        .y = (int16_t)lrint(y),
        .shift = state & GDK_SHIFT_MASK ? 1 : 0,
        .control = state & GDK_CONTROL_MASK ? 1 : 0,
        .alt = state & GDK_ALT_MASK ? 1 : 0,
        .meta = state & GDK_META_MASK ? 1 : 0,
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    pipe_event_flush();
}

typedef struct {
    int16_t direction;
    int16_t delta_x, delta_y;
} ScrollEvent;

_Static_assert(sizeof(ScrollEvent) == 6, "wrong ScrollEvent align");

static gboolean scroll_notify(GtkEventControllerScroll *self, gdouble dx, gdouble dy, gpointer data) {
    char command_type = 's';
    ScrollEvent e = {
        .direction = 4,
        .delta_x = (int16_t)lrint(dx),
        .delta_y = (int16_t)lrint(dy),
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    pipe_event_flush();
    return TRUE;
}

// Menu events

void s_menu_action(char *action) {
    char command_type = 'u';
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write_string(action);
    pipe_event_flush();
    layout_main_grab_focus();
}

// Clipboard events

typedef struct {
    int16_t format;
} ClipboardEvent;

_Static_assert(sizeof(ClipboardEvent) == 2, "wrong ClipboardEvent align");

static void clipboard_text_received(GObject *source_object, GAsyncResult *res, gpointer data) {
    char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source_object), res, NULL);
    if (text == NULL) {
        return;
    }
    char command_type = 'c';
    ClipboardEvent e = {
        .format = 1,
    };
    pipe_event_write(&command_type, sizeof command_type);
    pipe_event_write(&e, sizeof e);
    pipe_event_write_string(text);
    pipe_event_flush();
}

void request_clipboard(int clipboardtypeid) {
    GdkClipboard *clipboard = gdk_display_get_clipboard(gdk_display_get_default());
    gdk_clipboard_read_text_async(clipboard, NULL, clipboard_text_received, NULL);
}

// Clipboard funcs

void set_clipboard(int clipboardtypeid, void *data) {
    GValue value = G_VALUE_INIT;
    g_value_init(&value, G_TYPE_STRING);
    g_value_set_string(&value, data);
    GdkClipboard *clipboard = gtk_widget_get_clipboard(top);
    gdk_clipboard_set_value(clipboard, &value);
    g_value_unset(&value);
}

// Signal connect

void top_signal_connect() { g_signal_connect(top, "close-request", G_CALLBACK(write_general), (gpointer)&destroy); }

void top_signal_disconnect() {
    g_signal_handlers_disconnect_by_func(top, G_CALLBACK(write_general), (gpointer)&destroy);
}

static GtkEventController *keyEventController;
static GtkEventController *focusEventController;
static GtkGesture *gestureController;
static GtkEventController *motionEventController;
static GtkEventController *scrollEventController;

void layout_signal_connect(GtkWidget *scrolled, GtkAdjustment *adjustment) {
    g_signal_connect(top, "notify::default-width", G_CALLBACK(size_notify), scrolled);
    g_signal_connect(top, "notify::default-height", G_CALLBACK(size_notify), scrolled);
    g_signal_connect(adjustment, "changed", G_CALLBACK(adjustment_notify), scrolled);
    g_signal_connect(adjustment, "value-changed", G_CALLBACK(adjustment_notify), scrolled);

    keyEventController = gtk_event_controller_key_new();
    g_signal_connect(keyEventController, "key-pressed", G_CALLBACK(key_pressed), NULL);
    gtk_widget_add_controller(scrolled, keyEventController);

    focusEventController = gtk_event_controller_focus_new();
    g_signal_connect(focusEventController, "enter", G_CALLBACK(write_general), (gpointer)&keyboard_enter);
    g_signal_connect(focusEventController, "leave", G_CALLBACK(write_general), (gpointer)&keyboard_leave);
    gtk_widget_add_controller(scrolled, focusEventController);

    gestureController = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gestureController), 0);
    gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(gestureController), FALSE);
    g_signal_connect(gestureController, "pressed", G_CALLBACK(button_pressed), NULL);
    g_signal_connect(gestureController, "released", G_CALLBACK(button_released), NULL);
    g_signal_connect(gestureController, "unpaired-release", G_CALLBACK(button_released), NULL);
    gtk_widget_add_controller(scrolled, GTK_EVENT_CONTROLLER(gestureController));

    motionEventController = gtk_event_controller_motion_new();
    g_signal_connect(motionEventController, "motion", G_CALLBACK(motion_notify), NULL);
    g_signal_connect(motionEventController, "enter", G_CALLBACK(write_general), (gpointer)&motion_enter);
    g_signal_connect(motionEventController, "leave", G_CALLBACK(write_general), (gpointer)&motion_leave);
    gtk_widget_add_controller(scrolled, motionEventController);

    scrollEventController = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    g_signal_connect(scrollEventController, "scroll", G_CALLBACK(scroll_notify), NULL);
    gtk_widget_add_controller(scrolled, scrollEventController);
}

void layout_signal_disconnect(GtkWidget *scrolled, GtkAdjustment *adjustment) {
    g_signal_handlers_disconnect_by_func(top, G_CALLBACK(size_notify), scrolled);
    g_signal_handlers_disconnect_by_func(adjustment, G_CALLBACK(adjustment_notify), scrolled);

    g_signal_handlers_disconnect_by_func(keyEventController, G_CALLBACK(key_pressed), NULL);

    g_signal_handlers_disconnect_by_func(focusEventController, G_CALLBACK(write_general), (gpointer)&keyboard_enter);
    g_signal_handlers_disconnect_by_func(focusEventController, G_CALLBACK(write_general), (gpointer)&keyboard_leave);

    g_signal_handlers_disconnect_by_func(gestureController, G_CALLBACK(button_pressed), NULL);
    g_signal_handlers_disconnect_by_func(gestureController, G_CALLBACK(button_released), NULL);

    g_signal_handlers_disconnect_by_func(motionEventController, G_CALLBACK(motion_notify), NULL);
    g_signal_handlers_disconnect_by_func(motionEventController, G_CALLBACK(write_general), (gpointer)&motion_enter);
    g_signal_handlers_disconnect_by_func(motionEventController, G_CALLBACK(write_general), (gpointer)&motion_leave);

    g_signal_handlers_disconnect_by_func(scrollEventController, G_CALLBACK(scroll_notify), NULL);
}
