#pragma once

#include "ofxsImageEffect.h"

class GainMapExporterPluginFactory
    : public OFX::PluginFactoryHelper<GainMapExporterPluginFactory> {
public:
    GainMapExporterPluginFactory();
    void load() override {}
    void unload() override {}
    void describe(OFX::ImageEffectDescriptor& desc) override;
    void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum context) override;
    OFX::ImageEffect* createInstance(OfxImageEffectHandle handle, OFX::ContextEnum context) override;
};
