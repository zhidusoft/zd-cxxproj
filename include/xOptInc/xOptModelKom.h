#pragma once
// ***************************************************************
//  xOptModelKom   version:  1.0   -  date:  2026/12/18
//  -------------------------------------------------------------
//  KOM 1.0-rc1 (ABI 0.1) native adapter for xOptModelBase.
//  Loads KOM shared libraries (.so/.dylib/.dll) via komGetModule,
//  validates function tables with komCheckTable(), validates CBOR
//  with kom_cbor.h, and bridges xThermo -> KomThermoApi.
// ***************************************************************
#include "xOptInc/xOptModelBase.h"

#include <cstdint>
#include <string>
#include <vector>

class XOPT_API xOptModelKom : public xOptModelBase {
    ZCE_OBJECT_DECLARE;

  public:
    // module_path    Path to KOM dynamic library (.so / .dylib / .dll)
    // kom_type       Optional KOM model type inside the module (from UnitModel.json ProblemType).
    //                If empty, resolves against model_name_hint or the first entry in moduleInfo.
    // thermo_path    Optional path to xThermo property JSON database (e.g. minimal_property.json).
    //                Falls back to XTHERMO_PROPERTY_JSON environment variable when empty.
    // default_config Optional path to a JSON config file or inline JSON string ("{...}")
    //                supplying initial KOM parameters/private fields.
    // model_name_hint Optional registry name used only when kom_type is empty.
    xOptModelKom(const std::string& module_path,
                 const std::string& kom_type = std::string(),
                 const std::string& thermo_path = std::string(),
                 const std::string& default_config = std::string(),
                 const std::string& model_name_hint = std::string());

    ~xOptModelKom();

    int initializeModel() override;

    int setProblemType(XOPTF_PROBLEM_TYPE type) override;

    std::string getVersion() const override;

    xOptModelFixableVariables getFixableVariables() const override;

    xOptModelParameters getParameters() const override;

    xOptNameStrValueMap getParameterDescs() const override;

    int setParameters(const xOptModelParameters& parameters) override;

    int validateModel() const override;

    int prepareRuntime(const xOptParsedVariableArr& arr) override;

    int generateEstimate(std::vector<double>& init_x,
                         const xOptModelFixableVariables& fixed_values) override;

    int setInPortVariableValues(const xOptModelFixableVariables& nvpairs) override;

    int getPortNum(bool is_input_port) const override;

    xOptVarCompMap getVarCompMap(bool is_input_port, int port_index) const override;

    std::vector<ReportMetaInfo> getReportMetas() const override;

    ReportData getReportByMetaName(const std::string& name) const override;

    int getNumberOfSlate() const override;

    int getSlateIdOfPort(bool is_input_port, int port_index) const override;

    // Distinct non-fatal positive return from setSlate() when the slate is accepted
    // but the model's current parameters cannot yet be configured (KOM_ERR_INVALID_CONFIG).
    // Subsequent setParameters() may complete configuration; otherwise validateModel()
    // reports KOM_ERR_INVALID_CONFIG explicitly.
    static constexpr int kSlateConfigurePending = 1;

    int setSlate(int slate_index, const xOptSlate* slate) override;

    int setLanguage(const std::string& language_code) override;

    // ---- KOM-specific introspection & diagnostics ----

    std::string getKomModelType() const;

    std::vector<std::string> getPortNames(bool is_input_port) const;

    std::string getReportJsonByMetaName(const std::string& name) const;

    // Returns the last raw KomStatus from the active problem snapshot's evaluation
    // callbacks (e.g. KOM_ERR_EVALUATION = -4 while xOptProblem returns -1).
    int getLastEvaluationKomStatus() const;

    int64_t getThermoAcquireCount() const;

    int64_t getThermoReleaseCount() const;

    static int64_t getGlobalActiveThermoHandles();
};
