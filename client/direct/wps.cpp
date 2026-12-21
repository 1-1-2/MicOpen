// Public API patterns: Microsoft Windows-universal-samples/Samples/WiFiDirect.
// Independently implemented Win32 UI + C ABI; no legacy SoftAP or tethering.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "direct.h"
#include "pairing_policy.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.WiFiDirect.h>
#include <winrt/Windows.Networking.h>
#include <dwmapi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::Devices::Enumeration;
using namespace Windows::Devices::WiFiDirect;
namespace {
constexpr wchar_t className[] = L"MicLink.WiFiDirect.Selector.v1";
std::optional<bool> aepFlag(DeviceInformation const& target,wchar_t const* key);
struct PairPrompt {
  DevicePairingRequestedEventArgs args{nullptr};
  Deferral deferral{nullptr};
    ~PairPrompt() { try { if (deferral) deferral.Complete(); } catch (...) {} }
};
struct Picker {
    volatile LONG *cancel{};
    HWND window{}, list{}, status{}, button{}, pin{}, owner{};
    MicDirectTheme theme{RGB(245,246,248),RGB(235,237,241),RGB(25,28,33),RGB(100,105,115),RGB(0,110,180),0};
    HBRUSH background{}, surface{};
    std::mutex mutex;
    std::vector<DeviceInformation> devices;
    std::vector<std::shared_ptr<PairPrompt>> prompts;
    std::shared_ptr<PairPrompt> pendingPin;
    unsigned revision{}, drawn = ~0u;
    std::vector<hstring> drawnIds;
    std::atomic_bool done{false};
    bool compact{}, pairing{};
    std::atomic_bool aborted{false};
    std::atomic_int ceremony{-1};
    std::atomic_bool accepted{false};
    std::atomic_long pairingError{0};
    wchar_t const* stage = L"初始化";
    hstring pairingState;
    DeviceInformation choice{nullptr};
    ULONGLONG deadline = GetTickCount64() + 120000;
    ~Picker() {
        pendingPin.reset(); prompts.clear();
        if (background) DeleteObject(background);
        if (surface) DeleteObject(surface);
    }
};
bool cancelled(Picker const& p) {
    return InterlockedCompareExchange(p.cancel, 0, 0) != 0 || p.aborted;
}
void selectDevice(Picker& p) {
    std::lock_guard lock(p.mutex);
    auto i=SendMessageW(p.list,LB_GETCURSEL,0,0);
    if (i<0 || i>=(LRESULT)p.drawnIds.size()) return;
    auto selected=std::find_if(p.devices.begin(),p.devices.end(),[&](auto const& d){return d.Id()==p.drawnIds[(size_t)i];});
    if (selected==p.devices.end()) return;
    if (aepFlag(*selected,L"System.Devices.Aep.IsPresent")==false) return;
    p.choice=*selected; p.done=true;
}
void refresh(Picker& p) {
    std::lock_guard lock(p.mutex);
    if (p.pairing || p.drawn == p.revision) return;
    auto index = SendMessageW(p.list, LB_GETCURSEL, 0, 0);
    hstring selected = index >= 0 && index < (LRESULT)p.drawnIds.size() ? p.drawnIds[(size_t)index] : hstring{};
    p.drawnIds.clear();
    SendMessageW(p.list, LB_RESETCONTENT, 0, 0);
    for (auto const& d : p.devices) {
        // The system also enumerates cached paired endpoints. An explicitly
        // absent endpoint must not masquerade as a newly discovered phone.
        if (aepFlag(d,L"System.Devices.Aep.IsPresent")==false) continue;
        auto i = p.drawnIds.size(); p.drawnIds.push_back(d.Id());
        SendMessageW(p.list, LB_ADDSTRING, 0, (LPARAM)d.Name().c_str());
        if (d.Id()==selected) SendMessageW(p.list, LB_SETCURSEL, i, 0);
    }
    EnableWindow(p.button,SendMessageW(p.list,LB_GETCURSEL,0,0)!=LB_ERR);
    p.drawn = p.revision;
    SetWindowTextW(p.status, p.drawnIds.empty()
        ? L"正在搜索附近设备…\n请在手机选择无线直连并启动。"
        : L"点击手机名称完成选择。\n首次连接时还需在手机确认配对。");
}
void showPrompts(Picker& p) {
    std::vector<std::shared_ptr<PairPrompt>> incoming;
    { std::lock_guard lock(p.mutex); incoming.swap(p.prompts); }
    for (auto const& prompt:incoming) {
        if (cancelled(p)) continue;
        auto kind=prompt->args.PairingKind();
        if (kind==DevicePairingKinds::ConfirmOnly) {
            SetWindowTextW(p.status,L"正在请 Windows 确认配对…");
            prompt->args.Accept();
            p.accepted=true;
        } else if (kind==DevicePairingKinds::DisplayPin) {
            auto text=L"请在手机上输入此配对 PIN："+prompt->args.Pin()+L"\n确认后继续；此 PIN 不写入日志。";
            SetWindowTextW(p.status,text.c_str());
            prompt->args.Accept();
            p.accepted=true;
        } else if (kind==DevicePairingKinds::ProvidePin) {
            p.pendingPin=prompt;
            ShowWindow(p.pin,SW_SHOW); ShowWindow(p.button,SW_SHOW);
            SetWindowTextW(p.button,L"确认 PIN"); EnableWindow(p.button,TRUE);
            SetWindowTextW(p.status,L"请输入手机上显示的配对 PIN，然后点击确认。");
            SetFocus(p.pin);
        }
    }
}
LRESULT CALLBACK windowProc(HWND w, UINT m, WPARAM a, LPARAM b) {
    auto p = reinterpret_cast<Picker*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        p = reinterpret_cast<Picker*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)p);
    }
    if (!p) return DefWindowProcW(w,m,a,b);
    switch (m) {
    case WM_CREATE: {
        RECT rc{};GetClientRect(w,&rc);int width=rc.right;
        p->status = CreateWindowW(L"STATIC",L"正在初始化无线直连…",WS_CHILD|WS_VISIBLE,
            14,12,width-28,52,w,nullptr,nullptr,nullptr);
        p->list = CreateWindowExW(WS_EX_CLIENTEDGE,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|LBS_NOTIFY|WS_TABSTOP,
            14,70,width-28,150,w,(HMENU)100,nullptr,nullptr);
        p->pin = CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_NUMBER|ES_CENTER,
            14,100,width-28,28,w,(HMENU)101,nullptr,nullptr);
        SendMessageW(p->pin,EM_SETLIMITTEXT,8,0);
        p->button = CreateWindowW(L"BUTTON",L"选择",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            width-190,234,80,30,w,(HMENU)IDOK,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"取消",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            width-96,234,82,30,w,(HMENU)IDCANCEL,nullptr,nullptr);
        for (HWND c=GetWindow(w,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT))
            SendMessageW(c,WM_SETFONT,(WPARAM)GetStockObject(DEFAULT_GUI_FONT),TRUE);
        EnableWindow(p->button,FALSE);
        SetTimer(w,1,100,nullptr);
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT rc{};GetClientRect(w,&rc);FillRect((HDC)a,&rc,p->background);return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORBTN: {
        HDC dc=(HDC)a;
        bool field=(HWND)b==p->pin || (HWND)b==p->list;
        SetTextColor(dc,p->theme.text);SetBkColor(dc,field?p->theme.surface:p->theme.background);
        return (LRESULT)(field?p->surface:p->background);
    }
    case WM_DRAWITEM: {
        auto item=reinterpret_cast<DRAWITEMSTRUCT*>(b);
        if (item->CtlType!=ODT_BUTTON) break;
        FillRect(item->hDC,&item->rcItem,p->surface);
        FrameRect(item->hDC,&item->rcItem,p->background);
        wchar_t label[32]{};GetWindowTextW(item->hwndItem,label,32);
        SetBkMode(item->hDC,TRANSPARENT);
        SetTextColor(item->hDC,(item->itemState&ODS_DISABLED)?p->theme.muted:p->theme.text);
        DrawTextW(item->hDC,label,-1,&item->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if (item->itemState&ODS_FOCUS) {RECT focus=item->rcItem;InflateRect(&focus,-3,-3);DrawFocusRect(item->hDC,&focus);}
        return TRUE;
    }
    case WM_TIMER:
        if (cancelled(*p) || GetTickCount64() >= p->deadline) {
            p->aborted=true;p->done=true;p->pendingPin.reset();ShowWindow(w,SW_HIDE);
        } else {
            try {showPrompts(*p);if (!p->choice) refresh(*p);}
            catch (hresult_error const& e) {p->pairingError=e.code().value;p->aborted=true;p->pendingPin.reset();}
            catch (...) {p->pairingError=E_FAIL;p->aborted=true;p->pendingPin.reset();}
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(a)==IDCANCEL) { p->aborted=true;p->done=true;p->pendingPin.reset();ShowWindow(w,SW_HIDE); }
        else if (LOWORD(a)==IDOK && p->pendingPin) {
            wchar_t value[9]{};GetWindowTextW(p->pin,value,9);
            size_t n=wcslen(value);
            if ((n!=4 && n!=8) || std::any_of(value,value+n,[](wchar_t c){return c<L'0'||c>L'9';})) {
                SetWindowTextW(p->status,L"请输入手机显示的 4 位或 8 位数字 PIN。");return 0;
            }
            try {p->pendingPin->args.Accept(value);p->accepted=true;}
            catch (hresult_error const& e) {p->pairingError=e.code().value;p->aborted=true;}
            catch (...) {p->pairingError=E_FAIL;p->aborted=true;}
            p->pendingPin.reset();
            SecureZeroMemory(value,sizeof(value));SetWindowTextW(p->pin,L"");
            ShowWindow(p->pin,SW_HIDE);ShowWindow(p->button,SW_HIDE);
            SetWindowTextW(p->status,L"PIN 已提交，正在等待系统完成配对…");
        } else if (LOWORD(a)==100 && HIWORD(a)==LBN_SELCHANGE) {
            if (p->compact) selectDevice(*p);
            else EnableWindow(p->button,SendMessageW(p->list,LB_GETCURSEL,0,0)!=LB_ERR);
        } else if (!p->pairing && (LOWORD(a)==IDOK || (LOWORD(a)==100 && HIWORD(a)==LBN_DBLCLK))) selectDevice(*p);
        return 0;
    case WM_CLOSE:p->aborted=true;p->done=true;p->pendingPin.reset();ShowWindow(w,SW_HIDE);return 0;
    }
    return DefWindowProcW(w,m,a,b);
}
void pump(Picker& p) {
    MSG m;
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
        if (m.message==WM_QUIT) {p.aborted=true;break;}
        if (!IsDialogMessageW(p.window,&m)) {TranslateMessage(&m);DispatchMessageW(&m);}
    }
    if (InterlockedCompareExchange(p.cancel,0,0) || GetTickCount64()>=p.deadline) p.aborted=true;
    MsgWaitForMultipleObjects(0,nullptr,FALSE,30,QS_ALLINPUT);
}
template<class Operation> auto await(Picker& p, Operation const& op) {
    while (op.Status()==AsyncStatus::Started && !cancelled(p)) pump(p);
    if (cancelled(p)) {
        op.Cancel();p.pendingPin.reset();
        if (p.pairingError) throw hresult_error(hresult(p.pairingError.load()),L"提交系统配对确认失败");
        throw hresult_canceled();
    }
    return op.GetResults();
}
struct Session {
    bool apartment{};
    WiFiDirectAdvertisementPublisher publisher{nullptr};
    WiFiDirectDevice device{nullptr};
    ~Session() {
        try {if (device) device.Close();} catch (...) {}
        try {if (publisher) publisher.Stop();} catch (...) {}
        device=nullptr;publisher=nullptr;
        if (apartment) uninit_apartment();
    }
};
struct UiScope {
    std::shared_ptr<Picker> p;
    ~UiScope() {if (p->window) DestroyWindow(p->window);}
};
void createPicker(std::shared_ptr<Picker> const& p,int x=CW_USEDEFAULT,int y=CW_USEDEFAULT) {
    p->background=CreateSolidBrush(p->theme.background);p->surface=CreateSolidBrush(p->theme.surface);
    WNDCLASSW wc{};wc.lpfnWndProc=windowProc;wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=className;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) throw_last_error();
    if (x!=CW_USEDEFAULT) {
        POINT point{x,y};MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&mi)) {
            x=std::clamp<LONG>(x,mi.rcWork.left,std::max(mi.rcWork.left,mi.rcWork.right-380));
            y=std::clamp<LONG>(y,mi.rcWork.top,std::max(mi.rcWork.top,mi.rcWork.bottom-310));
        }
    }
    p->window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_CONTROLPARENT,className,
        p->pairing?L"MicLink · 配对手机":L"MicLink · 选择直连手机",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,x,y,380,310,p->owner,nullptr,wc.hInstance,p.get());
    if (!p->window) throw_last_error();
    BOOL dark=p->theme.dark;DwmSetWindowAttribute(p->window,20,&dark,sizeof(dark));
    if (p->compact) ShowWindow(p->button,SW_HIDE);
    if (p->pairing) {
        ShowWindow(p->list,SW_HIDE);ShowWindow(p->button,SW_HIDE);
        SetWindowTextW(p->status,L"正在配对与连接… 请查看手机上的确认提示。");
    }
}
void advertise(Session& session,Picker& p) {
    p.stage=L"启动本机直连广播";
    session.publisher=WiFiDirectAdvertisementPublisher();
    session.publisher.Advertisement().IsAutonomousGroupOwnerEnabled(false);
    session.publisher.Advertisement().LegacySettings().IsEnabled(false);
    session.publisher.Advertisement().ListenStateDiscoverability(
        WiFiDirectAdvertisementListenStateDiscoverability::Normal);
    session.publisher.Start();ULONGLONG start=GetTickCount64();
    while (session.publisher.Status()!=WiFiDirectAdvertisementPublisherStatus::Started && GetTickCount64()-start<5000 && !cancelled(p)) {
        if (session.publisher.Status()==WiFiDirectAdvertisementPublisherStatus::Aborted)
            throw hresult_error(E_FAIL,L"网卡或驱动无法启动 Wi-Fi Direct；请检查 Wi-Fi 开关及移动热点");
        pump(p);
    }
    if (cancelled(p)) throw hresult_canceled();
    if (session.publisher.Status()!=WiFiDirectAdvertisementPublisherStatus::Started)
        throw hresult_error(E_FAIL,L"无线直连启动超时，请检查网卡支持及 Wi-Fi 开关");
}
DeviceInformation discover(std::shared_ptr<Picker> const& p) {
    p->stage=L"搜索设备";
    auto watcher=DeviceInformation::CreateWatcher(WiFiDirectDevice::GetDeviceSelector(WiFiDirectDeviceSelectorType::AssociationEndpoint),
        {L"System.Devices.Aep.IsPaired",L"System.Devices.Aep.CanPair",L"System.Devices.Aep.IsPresent"});
    auto added=watcher.Added(auto_revoke,[p](auto const&,DeviceInformation const& d) noexcept {
        try {std::lock_guard lock(p->mutex);
            auto i=std::find_if(p->devices.begin(),p->devices.end(),[&](auto const& v){return v.Id()==d.Id();});
            if (i==p->devices.end() && p->devices.size()<128) {p->devices.push_back(d);++p->revision;}
        } catch (...) {}
    });
    auto removed=watcher.Removed(auto_revoke,[p](auto const&,DeviceInformationUpdate const& d) noexcept {
        try {std::lock_guard lock(p->mutex);std::erase_if(p->devices,[&](auto const& v){return v.Id()==d.Id();});++p->revision;} catch (...) {}
    });
    auto updated=watcher.Updated(auto_revoke,[p](auto const&,DeviceInformationUpdate const& d) noexcept {
        try {std::lock_guard lock(p->mutex);for (auto const& v:p->devices) if (v.Id()==d.Id()) {v.Update(d);++p->revision;break;}} catch (...) {}
    });
    auto stopping=std::make_shared<std::atomic_bool>(false);
    auto stopped=watcher.Stopped(auto_revoke,[p,stopping](auto const&,auto const&) noexcept {
        if (!stopping->load()) p->aborted=true;
    });
    watcher.Start();
    while (!p->done && !cancelled(*p)) pump(*p);
    // Set before Stop so the Stopped callback never cancels a valid selection.
    p->done=true;stopping->store(true);watcher.Stop();
    if (cancelled(*p) || !p->choice) throw hresult_canceled();
    return p->choice;
}
bool ipv4(std::string const& s) {
    unsigned a,b,c,d;char tail;
    return sscanf_s(s.c_str(),"%u.%u.%u.%u%c",&a,&b,&c,&d,&tail,1)==4 && a>0 && a<224 && a!=127 && b<256 && c<256 && d<256;
}
bool fillEndpoints(WiFiDirectDevice const& device,char* remote,int rcap,char* local,int lcap) {
    for (auto const& pair:device.GetConnectionEndpointPairs()) {
        auto r=to_string(pair.RemoteHostName().CanonicalName()),l=to_string(pair.LocalHostName().CanonicalName());
        if (ipv4(r) && ipv4(l)) {snprintf(remote,rcap,"%s",r.c_str());snprintf(local,lcap,"%s",l.c_str());return true;}
    }
    return false;
}
const wchar_t* pairingStatus(DevicePairingResultStatus status) {
    switch (status) {
    case DevicePairingResultStatus::Failed:return L"未知配对失败";
    case DevicePairingResultStatus::AuthenticationTimeout:return L"配对认证超时";
    case DevicePairingResultStatus::ConnectionRejected:return L"对端拒绝连接";
    case DevicePairingResultStatus::AuthenticationFailure:return L"配对认证失败";
    case DevicePairingResultStatus::RequiredHandlerNotRegistered:return L"配对方式不受支持";
    case DevicePairingResultStatus::OperationAlreadyInProgress:return L"系统已有配对操作正在进行";
    case DevicePairingResultStatus::RemoteDeviceHasAssociation:return L"对端已有连接关联";
    default:return L"系统未完成配对";
    }
}
std::optional<bool> aepFlag(DeviceInformation const& target,wchar_t const* key) {
    if (!target) return std::nullopt;
    auto props=target.Properties();
    if (!props.HasKey(key)) return std::nullopt;
    auto value=props.Lookup(key).try_as<IPropertyValue>();
    if (!value || value.Type()!=PropertyType::Boolean) return std::nullopt;
    return value.GetBoolean();
}
wchar_t const* flagName(std::optional<bool> flag) {
    return !flag.has_value()?L"未知":*flag?L"是":L"否";
}
DeviceInformation resolveDevice(Picker& p,hstring const& id) {
    return await(p,DeviceInformation::CreateFromIdAsync(id,
        {L"System.Devices.Aep.IsPaired",L"System.Devices.Aep.CanPair",L"System.Devices.Aep.IsPresent"},
        DeviceInformationKind::AssociationEndpoint));
}
void connectDevice(Session& session,std::shared_ptr<Picker> const& p,DeviceInformation target,
                   char* remote,int rcap,char* local,int lcap) {
    p->stage=L"读取设备配对信息";
    if (!target) throw hresult_error(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND),L"所选设备记录已不可用，请重新搜索并选择手机");
    p->pairing=true;p->done=false;p->deadline=GetTickCount64()+90000;
    ShowWindow(p->list,SW_HIDE);ShowWindow(p->button,SW_HIDE);
    SetWindowTextW(p->status,L"正在配对与连接… 请查看手机上的确认提示。");
    WiFiDirectConnectionParameters params;
    params.GroupOwnerIntent(1);
    // Android has already created its group. Invitation lets the accepting GO
    // choose a supported WPS ceremony instead of forcing GO negotiation/PBC.
    params.PreferredPairingProcedure(WiFiDirectPairingProcedure::Invitation);
    auto methods=params.PreferenceOrderedConfigurationMethods();
    methods.Clear();
    methods.Append(WiFiDirectConfigurationMethod::PushButton);
    auto kinds=WiFiDirectConnectionParameters::GetDevicePairingKinds(
        WiFiDirectConfigurationMethod::PushButton);
    auto paired=aepFlag(target,L"System.Devices.Aep.IsPaired");
    auto canPair=aepFlag(target,L"System.Devices.Aep.CanPair");
    bool isPaired=paired.value_or(target.Pairing().IsPaired());
    auto present=aepFlag(target,L"System.Devices.Aep.IsPresent");
    p->pairingState=hstring(L"端点已配对=")+flagName(paired)+L"，可配对="+flagName(canPair)+L"，在场="+flagName(present);
    if (present==false)
        throw hresult_error(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED),L"所选设备已不在场，请重新搜索并选择手机");
    bool reuseTried=false;
    int reuseAttempts=0;
    if (isPaired) {
        /* The phone keeps its GO alive between computer sessions and the AEP
         * pairing record still holds valid credentials. Reusing it avoids a
         * fragile UnpairAsync + WPS round-trip (Windows can return AccessDenied
         * here while the same record connects fine). It can fail transiently
         * while the phone is still settling after a disconnect, so retry within
         * a bounded window before touching UnpairAsync. If the phone recreated
         * its group with new credentials, fall back to the normal unpair + WPS
         * path below. */
        reuseTried=true;
        p->stage=L"复用现有配对";
        SetWindowTextW(p->status,L"正在用已有配对重连手机…");
        ULONGLONG savedDeadline=p->deadline;
        ULONGLONG reuseUntil=GetTickCount64()+12000;
        bool userStopped=false;
        while (!cancelled(*p) && GetTickCount64()<reuseUntil) {
            ++reuseAttempts;
            p->deadline=reuseUntil;
            p->aborted=false;
            try {
                auto existing=await(*p,WiFiDirectDevice::FromIdAsync(target.Id()));
                if (existing) {
                    if (existing.ConnectionStatus()==WiFiDirectConnectionStatus::Connected) {
                        p->stage=L"读取直连地址";
                        if (fillEndpoints(existing,remote,rcap,local,lcap)) {
                            /* Do not leave the advertisement running through an
                             * existing-pairing session: previous teardown stopped
                             * it only after device.Close(), which left Windows
                             * refusing the next pair/unpair (AccessDenied). */
                            try {if (session.publisher) session.publisher.Stop();} catch (...) {}
                            session.publisher=nullptr;
                            p->deadline=savedDeadline;
                            ULONGLONG stopUntil=GetTickCount64()+300;
                            while (GetTickCount64()<stopUntil && !cancelled(*p)) pump(*p);
                            session.device=existing;
                            return;
                        }
                    }
                    try {existing.Close();} catch (...) {}
                }
            } catch (hresult_canceled const&) {
                if (InterlockedCompareExchange(p->cancel,0,0)!=0 || (p->aborted && GetTickCount64()<reuseUntil))
                    userStopped=true;
                /* Deadline reached: no time left for another attempt. */
                break;
            } catch (...) {}
            p->aborted=false;
            if (cancelled(*p)) break;
            ULONGLONG nextTry=GetTickCount64()+1200;
            while (GetTickCount64()<nextTry && !cancelled(*p) && GetTickCount64()<reuseUntil) pump(*p);
            if (GetTickCount64()>=reuseUntil) break;
        }
        p->aborted=false;
        p->deadline=savedDeadline;
        if (userStopped || cancelled(*p)) throw hresult_canceled();
        p->pairingState=L"已尝试复用现有配对但未连上";
        SetWindowTextW(p->status,L"正在配对与连接… 请查看手机上的确认提示。");
        p->stage=L"清理旧配对记录";
    }
    if (isPaired) {
        p->stage=L"清理旧配对记录";
        bool unpairOk=false;
        DeviceUnpairingResultStatus unpairStatus=DeviceUnpairingResultStatus::Failed;
        int unpairTries=0;
        for (; unpairTries<3 && !cancelled(*p); ++unpairTries) {
            if (unpairTries>0) {
                ULONGLONG retryUntil=GetTickCount64()+1500;
                while (GetTickCount64()<retryUntil && !cancelled(*p)) pump(*p);
            }
            auto unpair=await(*p,target.Pairing().UnpairAsync());
            unpairStatus=unpair.Status();
            if (unpairStatus==DeviceUnpairingResultStatus::Unpaired
                || unpairStatus==DeviceUnpairingResultStatus::AlreadyUnpaired) {
                unpairOk=true;
                break;
            }
        }
        p->pairingState=hstring(L"旧端点清理=")+
            (unpairOk?L"是":L"否")+L"(status="+to_hstring((int)unpairStatus)+
            L"，尝试="+to_hstring(unpairTries+(unpairOk?1:0))+L")";
        if (reuseTried) p->pairingState=p->pairingState+L"，已尝试复用现有配对"+to_hstring(reuseAttempts)+L"次";
        if (cancelled(*p)) throw hresult_canceled();
        if (!unpairOk)
            throw hresult_error(E_FAIL,
                L"无法清理旧的配对记录；请让手机保持“无线直连”等待页并可发现后重试，仍失败可在 Windows 设置中移除该手机配对后重试；清理状态="+
                to_hstring((int)unpairStatus));
        ULONGLONG waitUntil=GetTickCount64()+3000;
        while (GetTickCount64()<waitUntil && !cancelled(*p)) pump(*p);
        target=resolveDevice(*p,target.Id());
        isPaired=aepFlag(target,L"System.Devices.Aep.IsPaired").value_or(target.Pairing().IsPaired());
    }
    if (!isPaired) {
        // Keep advertising while clearing a stale pairing record; UnpairAsync
        // can return AccessDenied without it. Once pairing is actually about
        // to start, stop advertising so Windows does not compete with the
        // phone GO during the invitation (matches the working Python probe).
        try {if (session.publisher) session.publisher.Stop();} catch (...) {}
        session.publisher=nullptr;
        ULONGLONG publisherStopUntil=GetTickCount64()+300;
        while (GetTickCount64()<publisherStopUntil && !cancelled(*p)) pump(*p);
        p->stage=L"系统配对";
        ULONGLONG started=GetTickCount64();
        auto custom=target.Pairing().Custom();
        auto pairing=custom.PairingRequested(auto_revoke,[p](auto const&,DevicePairingRequestedEventArgs const& e) noexcept {
            try {
                p->ceremony=(int)e.PairingKind();
                if (cancelled(*p)) return;
                if (e.PairingKind()==DevicePairingKinds::ConfirmOnly) {
                    /* Accept must run on this pairing event thread; an earlier
                     * UI-thread timer Accept was reported as accepted but never
                     * started WPS. The old 30s Sleep only copied the probe's
                     * fixed delay and is not a protocol requirement. Accept now
                     * and let the phone's "连接" confirmation drive the rest. */
                    auto deferral=e.GetDeferral();
                    SetWindowTextW(p->status,L"请在手机上点“连接”确认邀请。\n确认后会自动继续。");
                    if (!cancelled(*p)) {
                        e.Accept();
                        p->accepted=true;
                    }
                    deferral.Complete();
                } else if (e.PairingKind()==DevicePairingKinds::DisplayPin
                    || e.PairingKind()==DevicePairingKinds::ProvidePin) {
                    auto prompt=std::make_shared<PairPrompt>();prompt->args=e;prompt->deferral=e.GetDeferral();
                    std::lock_guard lock(p->mutex);p->prompts.push_back(prompt);
                }
            } catch (hresult_error const& error) {p->pairingError=error.code().value;p->aborted=true;}
            catch (...) {p->pairingError=E_FAIL;p->aborted=true;}
        });
        auto result=await(*p,custom.PairAsync(kinds,DevicePairingProtectionLevel::Default,params));
        auto pairElapsed=GetTickCount64()-started;
        pairing.revoke();p->pendingPin.reset();
        bool freshlyPaired=false;
        if (result.Status()==DevicePairingResultStatus::Failed) {
            p->stage=L"复核系统配对状态";
            try {
                auto fresh=resolveDevice(*p,target.Id());
                auto freshFlag=aepFlag(fresh,L"System.Devices.Aep.IsPaired");
                freshlyPaired=freshFlag.value_or(false);
                p->pairingState=p->pairingState+L"，失败后复核已配对="+flagName(freshFlag);
            } catch (hresult_canceled const&) {throw;}
            catch (hresult_error const& error) {
                p->pairingState=p->pairingState+L"，复核错误="+to_hstring(error.code().value);
            }
        }
        p->stage=L"系统配对";
        if (!mic_direct_pairing_allows_session(result.Status(),freshlyPaired))
            throw hresult_error(E_FAIL,hstring(pairingStatus(result.Status()))+L"，状态="+to_hstring((int)result.Status())+
                L"；过程=Invitation，方式="+to_hstring(p->ceremony.load())+
                L"，确认已提交="+(p->accepted.load()?L"是":L"否")+
                L"，耗时="+to_hstring(pairElapsed)+L"ms。尚未进入音频握手。");
    }
    p->stage=L"建立直连会话";
    // Pairing settings were applied above. Reuse the resulting profile as in
    // Microsoft's connector sample, rather than requesting Invitation twice.
    session.device=await(*p,WiFiDirectDevice::FromIdAsync(target.Id()));
    if (!session.device) throw hresult_error(E_FAIL,L"无法建立无线直连会话");
    if (session.device.ConnectionStatus()!=WiFiDirectConnectionStatus::Connected)
        throw hresult_error(E_FAIL,L"配对记录已存在，但无线直连链路尚未建立");
    p->stage=L"读取直连地址";
    if (fillEndpoints(session.device,remote,rcap,local,lcap)) return;
    throw hresult_error(E_FAIL,L"无线直连已建立，但系统没有提供 IPv4 端点");
}
void report(Picker const& p,char* error,int cap) noexcept {
    try {throw;} catch (hresult_canceled const&) {snprintf(error,cap,"无线直连已取消或超时");}
    catch (hresult_error const& e) {
        auto text=to_string(e.message()),stage=to_string(p.stage),state=to_string(p.pairingState);
        char const* hint=e.code()==HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
            ? "；设备记录或关联可能已失效，请重新搜索并选择手机" : "";
        snprintf(error,cap,"无线直连[%s]：%s%s%s%s (0x%08X)",stage.c_str(),text.c_str(),hint,
            state.empty()?"":"；",state.c_str(),(unsigned)e.code().value);
    }
    catch (...) {snprintf(error,cap,"无线直连初始化失败，请检查系统及网卡支持");}
}
}
extern "C" __declspec(dllexport) void* __cdecl ml_direct_wps_open(volatile LONG* cancel,HWND owner,
    MicDirectTheme const* theme,char* remote,int rcap,char* local,int lcap,char* error,int cap) {
    if (!cancel || !remote || rcap<16 || !local || lcap<16 || !error || cap<1) return nullptr;
    remote[0]=local[0]=error[0]=0;
    if (InterlockedCompareExchange(cancel,0,0)) {snprintf(error,cap,"无线直连已取消");return nullptr;}
    auto session=std::make_unique<Session>();auto p=std::make_shared<Picker>();
    p->cancel=cancel;p->owner=owner;if (theme) p->theme=*theme;
    UiScope ui{p};
    try {
        init_apartment(apartment_type::single_threaded);session->apartment=true;
        createPicker(p);advertise(*session,*p);auto target=discover(p);
        connectDevice(*session,p,target,remote,rcap,local,lcap);return session.release();
    } catch (...) {report(*p,error,cap);return nullptr;}
}
extern "C" __declspec(dllexport) void __cdecl ml_direct_wps_close(void* value) {
    delete static_cast<Session*>(value);
}
