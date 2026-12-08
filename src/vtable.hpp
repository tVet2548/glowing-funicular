#pragma once
#include <span> // events.hpp uses std::span without including it
#include "events.hpp"

// Fills the vtable that recorder mods get from FetchVTableEvent. false = this VTABLE_VERSION is not served.
bool provideVTable(ffmpeg::events::impl::VTable& vt, size_t version);
