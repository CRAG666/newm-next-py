#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <newm/newm.h>

#define MAX_DEPTH 32

/*
 * Embeds Python to run the configuration. Everything a configuration imports from newm is defined here, and does
 * nothing but calling newm_action.
 */
static pthread_t main_thread;
static PyObject* table_type;
static PyObject* layout;
static PyObject* current; // What the configuration in use has defined, for eval

static struct newm_value* to_value(PyObject* object, int depth);
static PyObject* from_value(const struct newm_value* value);

/* Returns the exception set as text, which is cleared */
static char* take_error(void){
    PyObject* exception = PyErr_GetRaisedException();
    PyObject* traceback = PyImport_ImportModule("traceback");
    PyObject* lines = traceback ? PyObject_CallMethod(traceback, "format_exception", "O", exception) : NULL;
    PyObject* empty = PyUnicode_FromString("");
    PyObject* text = lines && empty ? PyUnicode_Join(empty, lines) : NULL;
    const char* message = text ? PyUnicode_AsUTF8(text) : NULL;
    char* result = strdup(message ? message : "unknown error");
    PyErr_Clear();
    Py_XDECREF(text);
    Py_XDECREF(empty);
    Py_XDECREF(lines);
    Py_XDECREF(traceback);
    Py_XDECREF(exception);
    return result;
}

static void report_error(void){
    char* error = take_error();
    fprintf(stderr, "Config: %s\n", error);
    free(error);
}

/*
 * Values
 */
static struct newm_value* call_function(void* data, size_t argc, struct newm_value* const* argv){
    PyGILState_STATE gil = PyGILState_Ensure();
    struct newm_value* value = NULL;
    PyObject* args = PyTuple_New(argc);
    for(size_t i=0; args && i<argc; i++){
        PyObject* argument = from_value(argv[i]);
        if(!argument) Py_CLEAR(args);
        else PyTuple_SET_ITEM(args, i, argument);
    }
    PyObject* result = args ? PyObject_CallObject(data, args) : NULL;
    if(result) value = to_value(result, 0);
    if(PyErr_Occurred()) report_error();
    Py_XDECREF(result);
    Py_XDECREF(args);
    PyGILState_Release(gil);
    return value;
}

static void destroy_function(void* data){
    PyGILState_STATE gil = PyGILState_Ensure();
    Py_DECREF((PyObject*)data);
    PyGILState_Release(gil);
}

/* The name, or where to find a lambda */
static char* describe_function(PyObject* function){
    char* description = NULL;
    PyObject* own_name = PyObject_GetAttrString(function, "__name__");
    bool is_lambda = own_name && PyUnicode_Check(own_name) && PyUnicode_CompareWithASCIIString(own_name, "<lambda>") == 0;
    PyObject* code = is_lambda ? PyObject_GetAttrString(function, "__code__") : NULL;
    PyObject* file = code ? PyObject_GetAttrString(code, "co_filename") : NULL;
    PyObject* line = code ? PyObject_GetAttrString(code, "co_firstlineno") : NULL;
    PyErr_Clear();
    /* That of an action is self, see layout_getattro */
    PyObject* self = file ? NULL : PyObject_GetAttrString(function, "__self__");
    PyObject* name = file ? NULL : self && PyUnicode_Check(self) ? Py_NewRef(self) : Py_XNewRef(own_name);
    const char* path = file ? PyUnicode_AsUTF8(file) : name ? PyUnicode_AsUTF8(name) : NULL;
    if(path && line){
        const char* base = strrchr(path, '/');
        if(asprintf(&description, "%s:%ld", base ? base + 1 : path, PyLong_AsLong(line)) < 0) description = NULL;
    }else if(path){
        description = strdup(path);
    }
    PyErr_Clear();
    Py_XDECREF(name);
    Py_XDECREF(self);
    Py_XDECREF(line);
    Py_XDECREF(file);
    Py_XDECREF(code);
    Py_XDECREF(own_name);
    return description;
}

static struct newm_value* to_function(PyObject* object){
    struct newm_value* value = newm_function(call_function, destroy_function, Py_NewRef(object));
    value->function.name = describe_function(object);
    return value;
}

static struct newm_value* to_table(PyObject* dict, int depth){
    struct newm_value* table = newm_table();
    PyObject* key, *item;
    Py_ssize_t position = 0;
    while(PyDict_Next(dict, &position, &key, &item)){
        PyObject* text = PyObject_Str(key);
        const char* name = text ? PyUnicode_AsUTF8(text) : NULL;
        if(name) newm_table_set(table, name, to_value(item, depth));
        else PyErr_Clear();
        Py_XDECREF(text);
    }
    return table;
}

static struct newm_value* to_list(PyObject* sequence, int depth){
    struct newm_value* list = newm_list();
    for(Py_ssize_t i=0; i<PySequence_Fast_GET_SIZE(sequence); i++) newm_list_add(list, to_value(PySequence_Fast_GET_ITEM(sequence, i), depth));
    return list;
}

/* newm.helper: Created by the core, which knows them by number */
struct helper {
    PyObject_HEAD
    int id;
    int sink;
    PyObject* display; // Of PaCtl, possibly NULL
};

static PyObject* helper_types[3];

static bool is_helper(PyObject* object){
    for(size_t i=0; i<3; i++) if((PyObject*)Py_TYPE(object) == helper_types[i]) return true;
    return false;
}

/* The core animates on its own. There are configurations calling it all the time, but nothing to do */
static PyObject* backlight_update(PyObject* self, PyObject* unused){
    Py_RETURN_NONE;
}

static struct newm_value* to_value(PyObject* object, int depth){
    if(object == Py_None || depth == MAX_DEPTH) return NULL;
    if(PyBool_Check(object)) return newm_bool(object == Py_True);
    if(PyLong_Check(object) || PyFloat_Check(object)) return newm_number(PyFloat_AsDouble(object));
    if(PyUnicode_Check(object)) return newm_string(PyUnicode_AsUTF8(object));
    if(PyDict_Check(object)) return to_table(object, depth + 1);
    if(PyList_Check(object) || PyTuple_Check(object)) return to_list(object, depth + 1);
    if(object == layout) return newm_layout_value();
    if(is_helper(object)) return newm_number(((struct helper*)object)->id);
    if(PyCFunction_Check(object) && PyCFunction_GetFunction(object) == backlight_update) return NULL;
    if(PyCallable_Check(object)) return to_function(object);

    PyObject* path = PyOS_FSPath(object);
    struct newm_value* value = path && PyUnicode_Check(path) ? newm_string(PyUnicode_AsUTF8(path)) : NULL;
    Py_XDECREF(path);
    PyErr_Clear();
    return value;
}

static PyObject* from_value(const struct newm_value* value){
    switch(newm_type(value)){
    case NEWM_BOOL: return PyBool_FromLong(value->boolean);
    case NEWM_NUMBER:
        if(value->number == floor(value->number) && fabs(value->number) < 1e15) return PyLong_FromDouble(value->number);
        return PyFloat_FromDouble(value->number);
    case NEWM_STRING: return PyUnicode_DecodeUTF8(value->string, strlen(value->string), "replace");
    case NEWM_LAYOUT: return Py_NewRef(layout);
    case NEWM_FUNCTION:
        if(value->function.call == call_function) return Py_NewRef(value->function.data);
        Py_RETURN_NONE;
    case NEWM_LIST:
    case NEWM_TABLE: {
        PyObject* items = value->type == NEWM_LIST ? PyList_New(0) : PyObject_CallNoArgs(table_type);
        for(size_t i=0; items && i<value->list.n; i++){
            PyObject* item = from_value(value->list.items[i]);
            int status = !item ? -1 : value->type == NEWM_LIST ? PyList_Append(items, item) : PyDict_SetItemString(items, value->list.keys[i], item);
            Py_XDECREF(item);
            if(status) Py_CLEAR(items);
        }
        return items;
    }
    default: Py_RETURN_NONE;
    }
}

/*
 * Actions. Takes over the references to argv
 */
static PyObject* run_action(const char* name, size_t argc, struct newm_value** argv){
    char* error = NULL;
    struct newm_value* result = NULL;
    if(!PyErr_Occurred() && !pthread_equal(pthread_self(), main_thread)) error = strdup("Not possible in another thread");
    else if(!PyErr_Occurred()) result = newm_action(name, argc, argv, &error);
    for(size_t i=0; i<argc; i++) newm_unref(argv[i]);
    if(error) PyErr_Format(PyExc_RuntimeError, "%s: %s", name, error);
    free(error);
    PyObject* object = PyErr_Occurred() ? NULL : from_value(result);
    newm_unref(result);
    return object;
}

/* What can be given by name */
static const struct { const char* action, *parameters[3]; } signatures[] = {
    { "basic_move", { "delta_i", "delta_j" } },
    { "basic_scale", { "delta_s" } },
    { "change_focused_view_workspace", { "ds" } },
    { "color_block", { "color" } },
    { "emit", { "name", "arg" } },
    { "ensure_locked", { "anim", "dim" } },
    { "focus_mark", { "name" } },
    { "focus_view", { "view" } },
    { "go_to_next_block", { "delta" } },
    { "jump", { "which", "everywhere" } },
    { "launch_app", { "cmd" } },
    { "mark", { "name", "view" } },
    { "merge_focused_block", { "delta_i", "delta_j" } },
    { "move", { "delta_i", "delta_j" } },
    { "move_focused_view", { "di", "dj" } },
    { "move_in_stack", { "delta" } },
    { "move_to_scratchpad", { "view" } },
    { "move_next_view", { "dv", "active_workspace" } },
    { "move_workspace", { "ds" } },
    { "name_block", { "name" } },
    { "pin_focused_view", { "side" } },
    { "resize_focused_view", { "di", "dj" } },
    { "spawn", { "cmd" } },
    { "toggle_fullscreen", { "defined_state" } },
    { "toggle_mark", { "name", "view" } },
    { "toggle_overview", { "only_active_workspace" } },
    { "toggle_scratchpad", { "view" } },
    { "unmark", { "name", "view" } }
};

#define MAX_ARGUMENTS 8

/* Default for those skipped, which are not None */
static struct newm_value* get_default(const char* action, size_t parameter){
    return !strcmp(action, "ensure_locked") && parameter == 0 ? newm_bool(true) : !strcmp(action, "move_next_view") && parameter == 0 ? newm_number(1) : NULL;
}

static PyObject* call_action(PyObject* self, PyObject* args, PyObject* kwargs){
    const char* name = PyUnicode_AsUTF8(self);
    size_t argc = PyTuple_GET_SIZE(args);
    struct newm_value* argv[MAX_ARGUMENTS] = { 0 };
    if(argc > MAX_ARGUMENTS) return PyErr_Format(PyExc_TypeError, "%s: Too many arguments", name);

    size_t signature = 0, n_signatures = sizeof(signatures) / sizeof(signatures[0]);
    while(signature < n_signatures && strcmp(signatures[signature].action, name)) signature++;
    size_t given = 0;
    for(size_t i=0; kwargs && signature < n_signatures && i<3 && signatures[signature].parameters[i]; i++){
        PyObject* value = PyDict_GetItemString(kwargs, signatures[signature].parameters[i]);
        if(!value || (size_t)PyTuple_GET_SIZE(args) > i) continue;
        for(; argc <= i; argc++) argv[argc] = argc < i ? get_default(name, argc) : to_value(value, 0);
        given++;
    }
    if(kwargs && given != (size_t)PyDict_GET_SIZE(kwargs)){
        for(size_t i=0; i<argc; i++) newm_unref(argv[i]);
        return PyErr_Format(PyExc_TypeError, "%s: Unexpected argument %R", name, kwargs);
    }
    for(Py_ssize_t i=0; i<PyTuple_GET_SIZE(args); i++) argv[i] = to_value(PyTuple_GET_ITEM(args, i), 0);
    return run_action(name, argc, argv);
}

/*
 * newm.layout.Layout: What is given to key_bindings
 */
static PyObject* layout_getattro(PyObject* self, PyObject* name){
    static PyMethodDef definition = { "action", (PyCFunction)(void*)call_action, METH_VARARGS | METH_KEYWORDS, NULL };
    const char* text = PyUnicode_AsUTF8(name);
    if(text && !strcmp(text, "ipc")) return Py_NewRef(self); // layout.ipc.emit
    if(text && newm_has_action(text)) return PyCFunction_New(&definition, name);
    return PyObject_GenericGetAttr(self, name);
}

static PyType_Slot layout_slots[] = {
    { Py_tp_getattro, layout_getattro },
    { 0 }
};
static PyType_Spec layout_spec = { "newm.layout.Layout", sizeof(PyObject), 0, Py_TPFLAGS_DEFAULT | Py_TPFLAGS_DISALLOW_INSTANTIATION, layout_slots };

/* newm.<action>, wherever there is no layout given */
static PyObject* find_action(PyObject* self, PyObject* name){
    const char* text = PyUnicode_AsUTF8(name);
    if(text && newm_has_action(text)) return PyObject_GetAttr(layout, name);
    return PyErr_Occurred() ? NULL : PyErr_Format(PyExc_AttributeError, "module 'newm' has no attribute %R", name);
}
static PyMethodDef find_action_definition = { "__getattr__", find_action, METH_O, NULL };

/*
 * newm.view.View: A dict with attributes
 */
static PyObject* table_getattro(PyObject* self, PyObject* name){
    PyObject* item = PyDict_GetItemWithError(self, name);
    if(item) return Py_NewRef(item);
    return PyErr_Occurred() ? NULL : PyObject_GenericGetAttr(self, name);
}

static PyType_Slot table_slots[] = {
    { Py_tp_getattro, table_getattro },
    { 0 }
};
static PyType_Spec table_spec = { "newm.view.View", 0, 0, Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE, table_slots };

/*
 * newm.helper
 */
static void dealloc_helper(PyObject* self){
    PyTypeObject* type = Py_TYPE(self);
    Py_XDECREF(((struct helper*)self)->display);
    type->tp_free(self);
    Py_DECREF(type);
}

static int create_helper(PyObject* self, const char* action, struct newm_value* argument){
    PyObject* id = run_action(action, 1, &argument);
    if(!id) return -1;
    ((struct helper*)self)->id = PyLong_AsLong(id);
    Py_DECREF(id);
    return PyErr_Occurred() ? -1 : 0;
}

static PyObject* call_helper(PyObject* self, const char* action, struct newm_value* argument){
    struct newm_value* argv[] = { newm_number(((struct helper*)self)->id), argument };
    return run_action(action, argument ? 2 : 1, argv);
}

/* What shows a percentage: WobRunner, a function, or an object with a method display */
static struct newm_value* to_display(PyObject* object){
    if(!object) return NULL;
    if(is_helper(object) || PyCallable_Check(object)) return to_value(object, 0);
    PyObject* method = NULL;
    PyObject_GetOptionalAttrString(object, "display", &method);
    struct newm_value* display = method ? to_value(method, 0) : NULL;
    Py_XDECREF(method);
    return display;
}

static int backlight_init(PyObject* self, PyObject* args, PyObject* kwargs){
    static char* names[] = { "args", "dim_factors", "anim_time", "bar_display", NULL };
    PyObject* values[4] = { NULL };
    if(!PyArg_ParseTupleAndKeywords(args, kwargs, "|OOOO", names, &values[0], &values[1], &values[2], &values[3])) return -1;
    static const char* const keys[] = { "args", "dim_factors", "anim_time", "display" };
    struct newm_value* options = newm_table();
    for(size_t i=0; i<4; i++) if(values[i]) newm_table_set(options, keys[i], i == 3 ? to_display(values[i]) : to_value(values[i], 0));
    return create_helper(self, "backlight_new", options);
}

static PyObject* backlight_get(PyObject* self, PyObject* unused){ return call_helper(self, "backlight_get", NULL); }
static PyObject* backlight_set(PyObject* self, PyObject* value){ return call_helper(self, "backlight_set", to_value(value, 0)); }
static PyObject* backlight_callback(PyObject* self, PyObject* event){ return call_helper(self, "backlight_callback", to_value(event, 0)); }

static PyMethodDef backlight_methods[] = {
    { "get", backlight_get, METH_NOARGS, NULL },
    { "set", backlight_set, METH_O, NULL },
    { "callback", backlight_callback, METH_O, NULL },
    { "update", backlight_update, METH_NOARGS, NULL },
    { 0 }
};

static int wob_init(PyObject* self, PyObject* args, PyObject* kwargs){
    static char* names[] = { "command", NULL };
    const char* command = "wob";
    if(!PyArg_ParseTupleAndKeywords(args, kwargs, "|s", names, &command)) return -1;
    return create_helper(self, "wob_new", newm_string(command));
}

static PyObject* wob_display(PyObject* self, PyObject* value){ return call_helper(self, "wob_display", to_value(value, 0)); }

static PyMethodDef wob_methods[] = {
    { "display", wob_display, METH_O, NULL },
    { 0 }
};

static int pactl_init(PyObject* self, PyObject* args, PyObject* kwargs){
    static char* names[] = { "sink", "bar_display", NULL };
    PyObject* display = NULL;
    struct helper* pactl = (struct helper*)self;
    if(!PyArg_ParseTupleAndKeywords(args, kwargs, "|iO", names, &pactl->sink, &display)) return -1;
    Py_XSETREF(pactl->display, Py_XNewRef(display));
    return 0;
}

static PyObject* pactl_mute(PyObject* self, PyObject* unused){
    const struct helper* pactl = (struct helper*)self;
    return run_action("pactl_mute", 2, (struct newm_value*[]){ newm_number(pactl->sink), to_display(pactl->display) });
}

static PyObject* pactl_volume(PyObject* self, PyObject* change){
    const struct helper* pactl = (struct helper*)self;
    return run_action("pactl_volume", 3, (struct newm_value*[]){ newm_number(pactl->sink), to_value(change, 0), to_display(pactl->display) });
}

static PyMethodDef pactl_methods[] = {
    { "mute", pactl_mute, METH_NOARGS, NULL },
    { "volume_adj", pactl_volume, METH_O, NULL },
    { 0 }
};

#define HELPER(name, type_name) \
    static PyType_Slot name##_slots[] = { \
        { Py_tp_new, PyType_GenericNew }, { Py_tp_init, name##_init }, { Py_tp_dealloc, dealloc_helper }, { Py_tp_methods, name##_methods }, { 0 } \
    }; \
    static PyType_Spec name##_spec = { "newm.helper." type_name, sizeof(struct helper), 0, Py_TPFLAGS_DEFAULT, name##_slots };
HELPER(backlight, "BacklightManager")
HELPER(wob, "WobRunner")
HELPER(pactl, "PaCtl")

/*
 * Modules
 */
static bool add_module(const char* name, PyObject* parent, const char* key, PyObject* value){
    PyObject* module = PyImport_AddModule(name);
    if(!module || !value || PyModule_AddObjectRef(module, key, value)) return false;
    /* Makes it a package */
    PyObject* path = PyList_New(0);
    if(!path || PyModule_AddObjectRef(module, "__path__", path)) return false;
    Py_DECREF(path);
    return !parent || !PyModule_AddObjectRef(parent, strrchr(name, '.') + 1, module);
}

static bool create_modules(void){
    PyObject* newm = PyImport_AddModule("newm");
    PyObject* layout_type = PyType_FromSpec(&layout_spec);
    table_type = PyType_FromSpecWithBases(&table_spec, (PyObject*)&PyDict_Type);
    layout = layout_type ? PyType_GenericAlloc((PyTypeObject*)layout_type, 0) : NULL;
    helper_types[0] = PyType_FromSpec(&backlight_spec);
    helper_types[1] = PyType_FromSpec(&wob_spec);
    helper_types[2] = PyType_FromSpec(&pactl_spec);
    PyObject* display_type = PyObject_CallFunction((PyObject*)&PyType_Type, "s(){}", "BarDisplay"); // To derive from
    if(!newm || !layout || !add_module("newm", NULL, "__doc__", Py_None) || !add_module("newm.layout", newm, "Layout", layout_type) ||
            !add_module("newm.view", newm, "View", table_type) || !add_module("newm.helper", newm, "BacklightManager", helper_types[0]) ||
            !add_module("newm.helper", newm, "WobRunner", helper_types[1]) || !add_module("newm.helper", newm, "PaCtl", helper_types[2]) ||
            !add_module("newm.helper", newm, "BarDisplay", display_type)) return false;
    Py_DECREF(display_type);

    static const struct { const char* name; long value; } constants[] = {
        { "MOD_SHIFT", 1 }, { "MOD_CAPS", 2 }, { "MOD_CTRL", 4 }, { "MOD_ALT", 8 },
        { "MOD_MOD2", 16 }, { "MOD_MOD3", 32 }, { "MOD_LOGO", 64 }, { "MOD_MOD5", 128 },
        { "TRANSFORM_NORMAL", 0 }, { "TRANSFORM_90", 1 }, { "TRANSFORM_180", 2 }, { "TRANSFORM_270", 3 },
        { "TRANSFORM_FLIPPED", 4 }, { "TRANSFORM_FLIPPED_90", 5 }, { "TRANSFORM_FLIPPED_180", 6 }, { "TRANSFORM_FLIPPED_270", 7 }
    };
    for(size_t i=0; i<sizeof(constants) / sizeof(constants[0]); i++) PyModule_AddIntConstant(newm, constants[i].name, constants[i].value);
    Py_DECREF(layout_type);
    PyObject* getter = PyCFunction_New(&find_action_definition, NULL);
    if(!getter || PyModule_AddObjectRef(newm, "__getattr__", getter)) return false;
    Py_DECREF(getter);
    return !PyErr_Occurred();
}

/*
 * Configuration
 */

/* Returns what has been defined in there */
static PyObject* run_file(const char* path){
    PyObject* io = PyImport_ImportModule("io");
    PyObject* file = io ? PyObject_CallMethod(io, "open_code", "s", path) : NULL;
    PyObject* source = file ? PyObject_CallMethod(file, "read", NULL) : NULL;
    PyObject* closed = file ? PyObject_CallMethod(file, "close", NULL) : NULL;
    PyObject* code = source && closed ? Py_CompileString(PyBytes_AsString(source), path, Py_file_input) : NULL;
    PyObject* module = code ? PyModule_New("config") : NULL;
    PyObject* names = module ? Py_NewRef(PyModule_GetDict(module)) : NULL;
    PyObject* result = NULL;
    if(names && !PyModule_AddStringConstant(module, "__file__", path) && !PyDict_SetItemString(names, "__builtins__", PyEval_GetBuiltins())){
        result = PyEval_EvalCode(code, names, names);
    }
    if(!result) Py_CLEAR(names);
    Py_XDECREF(result);
    Py_XDECREF(module);
    Py_XDECREF(code);
    Py_XDECREF(closed);
    Py_XDECREF(source);
    Py_XDECREF(file);
    Py_XDECREF(io);
    return names;
}

static struct newm_value* to_config(PyObject* names){
    struct newm_value* config = newm_table();
    PyObject* key, *item;
    Py_ssize_t position = 0;
    while(PyDict_Next(names, &position, &key, &item)){
        const char* name = PyUnicode_AsUTF8(key);
        if(name && name[0] != '_' && !PyModule_Check(item) && !PyType_Check(item)) newm_table_set(config, name, to_value(item, 0));
    }
    return config;
}

/* Modules next to it can be imported */
static void set_directory(const char* path){
    static PyObject* last = NULL;
    const char* name = strrchr(path, '/');
    PyObject* directory = name ? PyUnicode_DecodeFSDefaultAndSize(path, name - path) : PyUnicode_FromString(".");
    PyObject* search = PySys_GetObject("path");
    if(!directory || !search) return;
    Py_ssize_t index = last ? PySequence_Index(search, last) : -1;
    PyErr_Clear();
    if(index >= 0) PySequence_DelItem(search, index);
    PyList_Insert(search, 0, directory);
    Py_XSETREF(last, directory);
}

/* What newm-panel offers is possibly in a file of its own */
static void add_launcher(struct newm_value* config, const char* config_path){
    if(newm_get(config, "launcher")) return;
    const char* name = strrchr(config_path, '/');
    char* path;
    if(asprintf(&path, "%.*slauncher.py", name ? (int)(name - config_path + 1) : 0, config_path) < 0) return;
    if(!access(path, R_OK)){
        PyObject* names = run_file(path);
        if(names) newm_table_set(config, "launcher", to_config(names));
        else report_error();
        Py_XDECREF(names);
    }
    free(path);
}

static struct newm_value* load(const char* path, char** error){
    PyGILState_STATE gil = PyGILState_Ensure();
    struct newm_value* config = NULL;
    PyGC_Collect(); // Functions and their module refer to each other, so earlier configurations would pile up
    set_directory(path);
    PyObject* names = run_file(path);
    if(names){
        config = to_config(names);
        add_launcher(config, path);
    }
    if(PyErr_Occurred()){
        newm_unref(config);
        config = NULL;
        *error = take_error();
    }
    if(config) Py_XSETREF(current, Py_NewRef(names));
    Py_XDECREF(names);
    PyGILState_Release(gil);
    return config;
}

/* An expression or statements */
static struct newm_value* eval(const char* code, char** error){
    PyGILState_STATE gil = PyGILState_Ensure();
    PyObject* compiled = current ? Py_CompileString(code, "eval", Py_eval_input) : NULL;
    if(PyErr_Occurred() && PyErr_ExceptionMatches(PyExc_SyntaxError)){
        PyErr_Clear();
        compiled = Py_CompileString(code, "eval", Py_file_input);
    }
    PyObject* object = compiled ? PyEval_EvalCode(compiled, current, current) : NULL;
    struct newm_value* value = object ? to_value(object, 0) : NULL;
    if(PyErr_Occurred()) *error = take_error();
    Py_XDECREF(object);
    Py_XDECREF(compiled);
    PyGILState_Release(gil);
    return value;
}

int main(int argc, char** argv){
    static const struct newm_frontend frontend = {
        .name = "newm-py",
        .extension = "py",
        .default_config = DEFAULT_CONFIG,
        .session_command = "start-newm",
        .load = load,
        .eval = eval
    };

    PyConfig config;
    PyConfig_InitPythonConfig(&config);
    config.install_signal_handlers = 0;
    config.write_bytecode = 0;
    PyStatus status = PyConfig_SetBytesString(&config, &config.program_name, "python3");
    if(!PyStatus_Exception(status)) status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
    if(PyStatus_Exception(status)) Py_ExitStatusException(status);
    main_thread = pthread_self();
    if(!create_modules()){
        PyErr_Print();
        return EXIT_FAILURE;
    }

    /* Threads of the configuration may run whenever there is nothing to call */
    PyThreadState* state = PyEval_SaveThread();
    int result = newm_main(argc, argv, &frontend);
    PyEval_RestoreThread(state);
    Py_CLEAR(current);
    Py_CLEAR(layout);
    Py_CLEAR(table_type);
    for(size_t i=0; i<3; i++) Py_CLEAR(helper_types[i]);
    return Py_FinalizeEx() || result ? EXIT_FAILURE : EXIT_SUCCESS;
}
