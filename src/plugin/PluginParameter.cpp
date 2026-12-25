#include "PluginParameter.h"
#include <algorithm>
#include <cmath>

PluginParameter::PluginParameter(const String& name, float def_value, float min, float max, bool is_boolean)
    : _name(name)
    , _def_value(def_value)
    , _min(min)
    , _max(max)
    , _is_boolean(is_boolean)
    , _value(toNormalized(def_value))
{
}

PluginParameter::~PluginParameter()
{
}

float PluginParameter::getValue() const
{
    return _value;
}

void PluginParameter::setValue(float newValue)
{
    if (!std::isfinite(newValue))
        return;
    newValue = std::clamp(newValue, 0.0f, 1.0f);
    _value.store(_is_boolean ? (newValue >= 0.5f ? 1.0f : 0.0f) : newValue);
}

float PluginParameter::toNormalized(float value) const
{
    if (!std::isfinite(value) || _max <= _min)
        return 0.0f;
    return std::clamp((value - _min) / (_max - _min), 0.0f, 1.0f);
}

float PluginParameter::fromNormalized(float value) const
{
    value = std::clamp(value, 0.0f, 1.0f);
    if (_is_boolean)
        value = value >= 0.5f ? 1.0f : 0.0f;
    return _min + value * (_max - _min);
}

float PluginParameter::getDefaultValue() const
{
    return toNormalized(_def_value);
}

String PluginParameter::getName(int maximumStringLength) const
{
    return _name.substring(0, maximumStringLength);
}

String PluginParameter::getLabel() const
{
    return _name;
}

float PluginParameter::getValueForText(const String& text) const
{
    return toNormalized(text.getFloatValue());
}

bool PluginParameter::isBoolean() const
{
    return _is_boolean;
}

int PluginParameter::getNumSteps() const
{
    return _is_boolean ? 2 : AudioProcessorParameter::getNumSteps();
}

String PluginParameter::getText(float value, int maximumLength) const
{
    return String(fromNormalized(value), 3).substring(0, maximumLength > 0 ? maximumLength : 100);
}
