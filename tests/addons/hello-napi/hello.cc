// Minimal Node-API addon: the modern, ABI-stable path.
#include <node_api.h>

static napi_value Hello(napi_env env, napi_callback_info info) {
  napi_value str;
  napi_create_string_utf8(env, "hello from Node-API on GNU/Hurd", NAPI_AUTO_LENGTH, &str);
  return str;
}

static napi_value Init(napi_env env, napi_value exports) {
  napi_value fn;
  napi_create_function(env, "hello", NAPI_AUTO_LENGTH, Hello, nullptr, &fn);
  napi_set_named_property(env, exports, "hello", fn);
  return exports;
}

NAPI_MODULE(NODE_GYP_MODULE_NAME, Init)
