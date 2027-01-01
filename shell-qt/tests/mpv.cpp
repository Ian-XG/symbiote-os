// What src/daily/Mpv.h says of libmpv, held against the library's own headers.
// Compiled where there is libmpv-dev; there is nothing to run.
#include "../src/daily/Mpv.h"

#include <mpv/client.h>
#include <mpv/render_gl.h>

#define SAME(a, b) static_assert(int(a) == int(b), #b)
SAME(Mpv::String, MPV_FORMAT_STRING); SAME(Mpv::Flag, MPV_FORMAT_FLAG); SAME(Mpv::Int64, MPV_FORMAT_INT64); SAME(Mpv::Double, MPV_FORMAT_DOUBLE);
SAME(Mpv::Node, MPV_FORMAT_NODE); SAME(Mpv::NodeArray, MPV_FORMAT_NODE_ARRAY); SAME(Mpv::NodeMap, MPV_FORMAT_NODE_MAP);
SAME(Mpv::EvShutdown, MPV_EVENT_SHUTDOWN); SAME(Mpv::EvStartFile, MPV_EVENT_START_FILE); SAME(Mpv::EvEndFile, MPV_EVENT_END_FILE);
SAME(Mpv::EvFileLoaded, MPV_EVENT_FILE_LOADED); SAME(Mpv::EvPropertyChange, MPV_EVENT_PROPERTY_CHANGE); SAME(Mpv::EndError, MPV_END_FILE_REASON_ERROR);
SAME(Mpv::PApiType, MPV_RENDER_PARAM_API_TYPE); SAME(Mpv::PGlInit, MPV_RENDER_PARAM_OPENGL_INIT_PARAMS); SAME(Mpv::PGlFbo, MPV_RENDER_PARAM_OPENGL_FBO);
SAME(Mpv::PFlipY, MPV_RENDER_PARAM_FLIP_Y); SAME(Mpv::PWayland, MPV_RENDER_PARAM_WL_DISPLAY); SAME(Mpv::PBlock, MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME);
SAME(Mpv::PSwSize, MPV_RENDER_PARAM_SW_SIZE); SAME(Mpv::PSwFormat, MPV_RENDER_PARAM_SW_FORMAT); SAME(Mpv::PSwStride, MPV_RENDER_PARAM_SW_STRIDE); SAME(Mpv::PSwPointer, MPV_RENDER_PARAM_SW_POINTER);
SAME(Mpv::UpdateFrame, MPV_RENDER_UPDATE_FRAME);
SAME(sizeof(Mpv::NodeValue), sizeof(mpv_node)); SAME(offsetof(Mpv::NodeValue, format), offsetof(mpv_node, format));
SAME(sizeof(Mpv::NodeList), sizeof(mpv_node_list)); SAME(offsetof(Mpv::NodeList, keys), offsetof(mpv_node_list, keys));
SAME(sizeof(Mpv::Event), sizeof(mpv_event)); SAME(offsetof(Mpv::Event, data), offsetof(mpv_event, data));
SAME(offsetof(Mpv::Property, data), offsetof(mpv_event_property, data)); SAME(offsetof(Mpv::EndFile, error), offsetof(mpv_event_end_file, error));
SAME(sizeof(Mpv::RenderParam), sizeof(mpv_render_param)); SAME(sizeof(Mpv::GlInit), sizeof(mpv_opengl_init_params)); SAME(sizeof(Mpv::GlFbo), sizeof(mpv_opengl_fbo));
int main() { return 0; }
