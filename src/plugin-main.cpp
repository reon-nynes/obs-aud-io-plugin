#include "aud-io-common.hpp"
#include "aud-io-track-router.hpp"

#ifdef OBS_AUD_IO_HAS_UI
#include "aud-io-track-dialog.hpp"
#include <obs-frontend-api.h>
#endif

#include <aud_io.h>
#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-aud-io", "en-US")

MODULE_EXPORT const char *obs_module_name(void) {
    return "obs-aud-io";
}

MODULE_EXPORT const char *obs_module_description(void) {
    return "Bidirectional audcore/aud-io shared-memory audio source, filter, and track router";
}

#ifdef OBS_AUD_IO_HAS_UI
static void on_frontend_event(enum obs_frontend_event event, void *) {
    if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
        obs_aud_io::TrackRouter::instance().load_and_apply();
    } else if (event == OBS_FRONTEND_EVENT_EXIT) {
        obs_aud_io::TrackRouter::instance().shutdown();
    }
}

static void on_tools_menu_clicked(void *) {
    obs_aud_io::show_track_router_dialog();
}
#endif

bool obs_module_load(void) {
    blog(LOG_INFO, "[obs-aud-io] Loading plugin (aud-io SDK %s)", aud_io_version());

    obs_aud_io::register_aud_io_source();
    obs_aud_io::register_aud_io_filter();

#ifdef OBS_AUD_IO_HAS_UI
    obs_frontend_add_event_callback(on_frontend_event, nullptr);
    obs_frontend_add_tools_menu_item(
        obs_module_text("AudIo.Tracks.MenuTitle"),
        on_tools_menu_clicked,
        nullptr);
#else
    obs_aud_io::TrackRouter::instance().load_and_apply();
#endif

    return true;
}

void obs_module_unload(void) {
#ifdef OBS_AUD_IO_HAS_UI
    obs_frontend_remove_event_callback(on_frontend_event, nullptr);
#endif
    obs_aud_io::TrackRouter::instance().shutdown();
    blog(LOG_INFO, "[obs-aud-io] Plugin unloaded");
}
