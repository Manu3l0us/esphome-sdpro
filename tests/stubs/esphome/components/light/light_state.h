#pragma once
namespace esphome { namespace light {
struct Values { bool on{true}; float b{1}; bool is_on() const { return on; } float get_brightness() const { return b; } };
struct LightState; struct Call { LightState *l; bool on; float b{-1}; Call &set_brightness(float v) { b = v; return *this; } void perform(); };
struct LightState { Values remote_values; Call turn_on() { return {this, true}; } Call turn_off() { return {this, false}; } };
inline void Call::perform() { l->remote_values.on = on; if (b >= 0) l->remote_values.b = b; }
} }
