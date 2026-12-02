/*
  WebAssembly implementation of ravelCAPI::Ravel and ravelCAPI::Database.

  Replaces RavelCAPI/dynamicRavelCAPI.cc in the wasm build. Rather than
  dlopen()ing libravel, calls are delegated to the wasm build of the
  Ravel plugin (jsravel.js/jsravel.wasm), which is a separate
  Emscripten module with its own heap and its own canvas rendering.

  The plugin exposes ravel::Ravel through the RESTProcess interface:
  Module.Ravel(ctx2d, licenceToken) has call(path, jsonArgs) and
  list(), with results available as JSON from the returned wrapper.
  Sub-objects (eg handles.at(i)) are wrapped objects in turn.

  The host page supplies a factory that creates a plugin Ravel
  drawing on the same canvas context that Minsky draws on:

     const ravelModule=...;  // the loaded jsravel.js module
     minsky.setRavelPlugin(()=>new ravelModule.Ravel(ctx, token));

  Rendering: the plugin draws straight into the canvas context, using
  the context's current transformation. ravelWrap.cc has already
  translated and scaled the context when render() is called, so the
  CAPIRenderer argument is unused.

  wasm is single threaded, so the updateMutex of ravelCAPI::Ravel is not used.

  Not supported by the plugin, so not implemented here:
    - Database (no database support in the wasm plugin)
    - toXML/fromXML (use get/setRavelState)
    - sortByValue (hyperSlice is done by Minsky's own tensor chain)
*/

#include "dynamicRavelCAPI.h"
#include "capiRenderer.h"
#include "tensorInterface.h"
#include "hypercube.h"
#include "ravelState.xcd" // classdesc: enum keys, and JSON (un)packing of RavelState & co
#include "json_pack_base.h"
#include "json_unpack_base.h"
#include <classdesc_epilogue.h>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <algorithm>
#include <stdexcept>
#include <vector>
#include <string>

using namespace std;
using emscripten::val;

/// opaque handle declared in dynamicRavelCAPI.h
struct CAPIRavel
{
  val obj; ///< the plugin's Ravel object
  explicit CAPIRavel(val o): obj(std::move(o)) {}
  // embind objects must be explicitly freed
  ~CAPIRavel() {obj.call<void>("delete");}
  CAPIRavel(const CAPIRavel&)=delete;
  void operator=(const CAPIRavel&)=delete;
};
struct CAPIRavelDatabase {};

namespace
{
  val factory=val::undefined();
  string errorMsg;
  string versionFound="unavailable";

  bool factorySet() {return factory.typeOf().as<string>()=="function";}

  /// Call \a path on plugin object \a obj, with \a argsJson, a JSON array of arguments
  /// @return the result as JSON
  string rcallJson(const val& obj, const string& path, const string& argsJson)
  {
    try
      {
        CAPIRavel r(obj.call<val>("call",path,argsJson));
        return r.obj.call<string>("json");
      }
    catch (const std::exception&) {throw;}
    catch (...)
      {
        // a JS exception thrown by the plugin arrives as an opaque WebAssembly.Exception
        errorMsg="Ravel plugin call failed: "+path;
        throw runtime_error(errorMsg);
      }
  }

  /// as rcallJson, but arguments are a Javascript array, and the result is parsed into a value
  val rcall(const val& obj, const string& path, const val& args)
  {
    auto json=val::global("JSON");
    return json.call<val>("parse",rcallJson(obj,path,json.call<string>("stringify",args)));
  }

  val args() {return val::array();}
  template <class T, class... U>
  val args(T&& a, U&&... rest)
  {
    val r=args(std::forward<U>(rest)...);
    r.call<void>("unshift",val(std::forward<T>(a)));
    return r;
  }

  template <class T> val toJS(const vector<T>& x) {return val::array(x);}
  template <class T> vector<T> fromJS(const val& x)
  {
    if (x.isUndefined() || x.isNull()) return {};
    return emscripten::vecFromJSArray<T>(x);
  }

  // classdesc provides the conversion between enums and their names,
  // which the plugin uses in its JSON
  string orderName(ravel::HandleSort::Order o) {return classdesc::enumKey<ravel::HandleSort::Order>(int(o));}
  string reductionName(ravel::Op::ReductionOp o) {return classdesc::enumKey<ravel::Op::ReductionOp>(int(o));}

  /// JSON representation of \a x, as used by the plugin
  template <class T> string toJson(const T& x)
  {
    classdesc::json_pack_t jp;
    jp<<x;
    return classdesc::write(jp);
  }

  template <class T> T fromJson(const string& json)
  {
    classdesc::json_pack_t jp;
    classdesc::read(json,jp);
    T r;
    jp>>r;
    return r;
  }
}

EMSCRIPTEN_BINDINGS(WasmRavelCAPI)
{
  /// Supply a function creating a plugin Ravel object, drawing on
  /// Minsky's canvas context. Must be called before the first
  /// ravelCAPI::Ravel is created.
  emscripten::function("setRavelPlugin",
                       emscripten::optional_override([](const val& f) {factory=f;}));
}

namespace ravelCAPI
{
  bool available() {return factorySet();}
  bool notInstalled() {return !factorySet();}
  // TODO: the plugin should expose this (a static method on ravel::Ravel)
  bool ravelPro() {return versionFound.size()>=4 && versionFound.compare(versionFound.size()-4,4,"-pro")==0;}
  std::string lastError()
  {
    if (!factorySet() && errorMsg.empty()) return "Ravel wasm plugin not loaded";
    return errorMsg;
  }
  std::string version() {return versionFound;}
  int daysUntilExpired()
  {
    if (!factorySet()) return -1;
    // the plugin has no static entry point, so ask an instance
    CAPIRavel r(factory());
    return r.obj.call<bool>("licenseValid")? rcall(r.obj,"ravelDaysUntilExpiry",args()).as<int>(): -1;
  }
  std::string description(const RavelState&)
  {
    // the plugin only describes a live Ravel
    return "";
  }

#define RAVEL ravel->obj
  // call a method on the plugin Ravel
#define RCALL(...) rcall(ravel->obj,__VA_ARGS__)
  // call a method on handle \a axis of the plugin Ravel
  static CAPIRavel handleObj(const CAPIRavel* r, size_t axis)
  {
    return CAPIRavel(r->obj.call<val>("call",string("handles.at"),string("[")+to_string(axis)+"]"));
  }
#define HCALL(axis,...) rcall(handleObj(ravel,axis).obj,__VA_ARGS__)

  Ravel::Ravel()
  {
    if (!factorySet()) return;
    try
      {
        auto r=make_unique<CAPIRavel>(factory());
        if (!r->obj.call<bool>("licenseValid"))
          {
            errorMsg="Ravel license token invalid";
            return;
          }
        ravel=r.release();
        versionFound=RCALL("version",args()).as<string>();
        if (RCALL("ravelDaysUntilExpiry",args()).as<int>()<0)
          errorMsg="Expired";
      }
    catch (const std::exception& ex)
      {
        errorMsg=ex.what();
        delete ravel;
        ravel=nullptr;
      }
    catch (...)
      {
        errorMsg="Ravel plugin failed to initialise";
        delete ravel;
        ravel=nullptr;
      }
  }

  Ravel::~Ravel() {delete ravel;}

  void Ravel::clear() {if (ravel) RCALL("clear",args());}
  void Ravel::cancel(bool) {} // the plugin has no cancellable operations

  void Ravel::render(CAPIRenderer&) const
  {
    if (!ravel) return;
    // draws directly into the canvas context, relative to its current
    // transformation. Must be the embind method: call("render") is not supported
    ravel->obj.call<void>("render");
  }

  void Ravel::onMouseDown(double x, double y)
  {if (ravel) RCALL("onMouseDown",args(x,y));}
  void Ravel::onMouseUp(double x,double y)
  {if (ravel) RCALL("onMouseUp",args(x,y));}
  bool Ravel::onMouseMotion(double x,double y)
  {
    return ravel && RCALL("onMouseMotion",args(x,y)).as<bool>();
  }
  bool Ravel::onMouseOver(double x,double y)
  {
    return ravel && RCALL("onMouseOver",args(x,y)).as<bool>();
  }
  void Ravel::onMouseLeave()
  {if (ravel) RCALL("onMouseLeave",args());}
  void Ravel::rescale(double radius)
  {if (ravel) RCALL("rescale",args(radius));}

  double Ravel::radius() const
  {
    if (!ravel) return ravelDefaultRadius;
    return RCALL("radius",args()).as<double>();
  }
  size_t Ravel::rank() const
  {
    if (!ravel) return 0;
    return RCALL("rank",args()).as<size_t>();
  }
  std::string Ravel::description() const
  {
    if (!ravel) return "";
    return RCALL("description",args()).as<string>();
  }

  void Ravel::setExplain(const std::string& explain, double x, double y)
  {if (ravel) RCALL("setExplain",args(explain,x,y));}
  void Ravel::resetExplain()
  {if (ravel) RCALL("setExplain",args(string(),0.0,0.0));}
  std::string Ravel::explain(double x, double y)
  {
    if (!ravel) return "";
    return RCALL("explain",args(x,y)).as<string>();
  }

  std::vector<size_t> Ravel::outputHandleIds() const
  {
    if (!ravel) return {};
    return fromJS<size_t>(RCALL("handleIds",args()));
  }
  void Ravel::setOutputHandleIds(const std::vector<size_t>& ids)
  {
    if (!ravel) return;
    // the plugin selects output handles by name, through its state
    auto state=getRavelState();
    state.outputHandles.clear();
    for (auto i: ids)
      if (i<state.handleStates.size())
        state.outputHandles.push_back(state.handleStates[i].description);
    setRavelState(state);
  }
  unsigned Ravel::numHandles() const
  {
    if (!ravel) return 0;
    return RCALL("handles.size",args()).as<unsigned>();
  }
  int Ravel::selectedHandle() const
  {
    if (!ravel) return -1;
    return RCALL("selectedHandleId",args()).as<int>();
  }
  std::string Ravel::handleDescription(int h) const
  {
    if (!ravel) return "";
    return HCALL(h,"description",args()).as<string>();
  }
  void Ravel::setHandleDescription(int h, const std::string& description)
  {
    if (!ravel) return;
    HCALL(h,"description",args(description));
  }

  size_t Ravel::numSliceLabels(size_t axis) const
  {
    if (!ravel) return 0;
    return HCALL(axis,"sliceLabels.currentPermutation",args())["length"].as<size_t>();
  }
  size_t Ravel::numAllSliceLabels(size_t axis) const
  {
    if (!ravel) return 0;
    return HCALL(axis,"sliceLabels.size",args()).as<size_t>();
  }
  std::vector<std::string> Ravel::sliceLabels(size_t axis) const
  {
    if (!ravel) return {};
    // labels in original order, and the permutation selecting and ordering the visible ones
    auto all=fromJS<string>(HCALL(axis,"sliceLabels.labelsVector",args())["slices"]);
    vector<string> r;
    for (auto i: fromJS<size_t>(HCALL(axis,"sliceLabels.currentPermutation",args())))
      if (i<all.size()) r.push_back(all[i]);
    return r;
  }
  std::vector<std::string> Ravel::allSliceLabels(size_t axis, HandleSort::Order order) const
  {
    if (!ravel) return {};
    auto r=fromJS<string>(HCALL(axis,"sliceLabels.labelsVector",args())["slices"]);
    switch (order)
      {
      case HandleSort::forward: sort(r.begin(),r.end()); break;
      case HandleSort::reverse: sort(r.begin(),r.end(),greater<string>()); break;
      default: break; // original (or custom) order
      }
    return r;
  }

  void Ravel::displayFilterCaliper(size_t axis, bool display)
  {
    if (!ravel) return;
    HCALL(axis,"displayFilterCaliper",args(display));
  }
  void Ravel::setSlicer(size_t axis, const std::string& sliceLabel)
  {
    if (!ravel) return;
    HCALL(axis,"setSlicer",args(sliceLabel));
  }
  void Ravel::setCalipers(size_t axis, const std::string& l1, const std::string& l2)
  {
    if (!ravel) return;
    HCALL(axis,"setCalipers",args(l1,l2));
  }
  std::pair<size_t,size_t> Ravel::getCaliperPositions(size_t axis)
  {
    if (!ravel) return {};
    return {HCALL(axis,"sliceLabels.min",args()).as<size_t>(),
            HCALL(axis,"sliceLabels.max",args()).as<size_t>()};
  }
  void Ravel::setCaliperPositions(size_t axis, size_t p1, size_t p2)
  {
    if (!ravel) return;
    auto all=fromJS<string>(HCALL(axis,"sliceLabels.labelsVector",args())["slices"]);
    if (p1>=all.size() || p2>=all.size()) return;
    HCALL(axis,"setCalipers",args(all[p1],all[p2]));
  }
  void Ravel::orderLabels(size_t axis, HandleSort::Order order)
  {
    if (!ravel) return;
    HCALL(axis,"sliceLabels.order",args(orderName(order)));
  }

  void Ravel::nextReduction(Op::ReductionOp op)
  {if (ravel) RCALL("nextRedOp",args(reductionName(op)));}
  void Ravel::handleSetReduction(int h, Op::ReductionOp op)
  {
    if (!ravel) return;
    HCALL(h,"reductionOp",args(reductionName(op)));
  }

  void Ravel::applyCustomPermutation(size_t axis, const std::vector<size_t>& indices)
  {
    if (!ravel) return;
    HCALL(axis,"sliceLabels.customPermutation",args(toJS(indices)));
  }
  std::vector<size_t> Ravel::currentPermutation(size_t axis) const
  {
    if (!ravel) return {};
    return fromJS<size_t>(HCALL(axis,"sliceLabels.currentPermutation",args()));
  }

  void Ravel::addHandle(const std::string& description, const std::vector<std::string>& sliceLabels)
  {
    if (!ravel) return;
    RCALL("addHandle",args(description,toJS(sliceLabels)));
  }

  // the plugin has no XML serialisation, use get/setRavelState
  std::string Ravel::toXML() const {return "";}
  void Ravel::fromXML(const std::string&)
  {throw std::runtime_error("Ravel XML serialisation is not supported in WebAssembly");}

  HandleState Ravel::getHandleState(size_t handle) const
  {
    if (!ravel) return {};
    return fromJson<HandleState>(rcallJson(handleObj(ravel,handle).obj,"getHandleState","[]"));
  }
  void Ravel::setHandleState(size_t handle, const HandleState& handleState)
  {
    if (!ravel) return;
    rcallJson(handleObj(ravel,handle).obj,"setHandleState","["+toJson(handleState)+"]");
  }
  RavelState Ravel::getRavelState() const
  {
    if (!ravel) return {};
    return fromJson<RavelState>(rcallJson(ravel->obj,"getState","[]"));
  }
  void Ravel::setRavelState(const RavelState& rState)
  {
    if (!ravel) return;
    rcallJson(ravel->obj,"setState","["+toJson(rState)+"]");
  }

  void Ravel::adjustSlicer(int n)
  {if (ravel) RCALL("adjustSlicer",args(n));}
  void Ravel::redistributeHandles()
  {if (ravel) RCALL("redistributeHandles",args());}

  // The plugin's tensors live in its own heap, so tensor operations
  // are not delegated. Slicing is done by Minsky's own tensor chain,
  // driven by the plugin's Ravel state, as ravelWrap.cc does for the
  // main data path.
  civita::TensorPtr Ravel::hyperSlice(const civita::TensorPtr& arg) const
  {
    if (!arg) return nullptr;
    return ravel::createRavelChain(getRavelState(),arg).back();
  }
  // TODO: sorting by value needs the permutation computed from the
  // values, then applied with applyCustomPermutation
  void Ravel::sortByValue(const civita::TensorPtr&, HandleSort::Order)
  {throw std::runtime_error("Ravel::sortByValue is not yet supported in WebAssembly");}

  void Ravel::populateFromHypercube(const civita::Hypercube& hc)
  {
    if (!ravel) throw std::runtime_error(lastError());
    RCALL("populateFromHypercube",args(val::global("JSON").call<val>("parse",hc.json())));
  }

  // ---- Database: not available in the wasm plugin ----

  static const char* noDb="Ravel databases are not supported in WebAssembly";
  vector<string> Database::backends() {return {};}
  void Database::connect(const string&, const string&, const string&) {throw runtime_error(noDb);}
  void Database::close() {db=nullptr; m_connection={};}
  void Database::createTable(const string&, const DataSpec&) {throw runtime_error(noDb);}
  void Database::loadDatabase(const vector<string>&, const DataSpec&) {throw runtime_error(noDb);}
  void Database::loadDatabaseCallback(LoadDatabaseCallback) {}
  void Database::deduplicate(DuplicateKeyAction::Type, const DataSpec&) {throw runtime_error(noDb);}
  vector<string> Database::tableNames() const {return {};}
  vector<string> Database::numericalColumnNames() const {return {};}
  void Database::setAxisNames(const std::vector<std::string>&, const std::string&) {}
  void Database::fullHypercube(Ravel&) {throw runtime_error(noDb);}
  civita::TensorPtr Database::hyperSlice(const Ravel&) {throw runtime_error(noDb);}
}
