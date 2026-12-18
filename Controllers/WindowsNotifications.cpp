#include "WindowsNotifications.h"

#include <QCoreApplication>
#include <QDir>
#include <QTimer>
#include <QXmlStreamWriter>

#include <windows.h>
#include <notificationactivationcallback.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.h>

#include <algorithm>
#include <vector>

#include "InstallSource.h"
#include "Logging.h"

namespace {

constexpr wchar_t kAppId[] = L"MediaFlyouts.MediaFlyouts";
constexpr wchar_t kAppKey[] = L"Software\\Classes\\AppUserModelId\\MediaFlyouts.MediaFlyouts";
constexpr wchar_t kClassId[] = L"{139E8C18-C470-410E-B798-33870A0EC66F}";
constexpr wchar_t kClassKey[] = L"Software\\Classes\\CLSID\\{139E8C18-C470-410E-B798-33870A0EC66F}\\LocalServer32";

bool setRegistryString(const wchar_t* key, const wchar_t* name, const std::wstring& value) {
    const LONG result = RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value.c_str(),
                                        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    if(result != ERROR_SUCCESS) {
        LOG_ERROR("notifications: registry write failed ({})", result);
        return false;
    }
    return true;
}

struct NotificationActivator : winrt::implements<NotificationActivator, INotificationActivationCallback> {
    HRESULT __stdcall Activate(LPCWSTR, LPCWSTR, const NOTIFICATION_USER_INPUT_DATA*, ULONG) noexcept override {
        LOG_INFO("notifications: notification activated");
        return S_OK;
    }
};

struct NotificationFactory : winrt::implements<NotificationFactory, IClassFactory> {
    HRESULT __stdcall CreateInstance(IUnknown* outer, REFIID iid, void** result) noexcept override {
        if(!result)
            return E_POINTER;
        *result = nullptr;
        if(outer)
            return CLASS_E_NOAGGREGATION;
        try {
            return winrt::make<NotificationActivator>()->QueryInterface(iid, result);
        } catch(...) {
            const HRESULT resultCode = winrt::to_hresult();
            LOG_ERROR("notifications: activator creation failed (hr={:#x})",
                      static_cast<unsigned long>(resultCode));
            return resultCode;
        }
    }

    HRESULT __stdcall LockServer(BOOL) noexcept override { return S_OK; }
};

} // namespace

class WindowsNotifications::State {
    public:
        struct ActiveToast {
            quint64 id;
            winrt::Windows::UI::Notifications::ToastNotification toast;
        };

        bool packaged = false;
        bool initialized = false;
        DWORD registration = 0;
        quint64 nextId = 0;
        std::vector<ActiveToast> active;
};

WindowsNotifications::WindowsNotifications(QObject* parent)
    : QObject(parent), m_state(std::make_unique<State>()) {}

WindowsNotifications::~WindowsNotifications() {
    if(m_state->registration)
        CoRevokeClassObject(m_state->registration);
}

bool WindowsNotifications::initialize() {
    if(m_state->initialized)
        return true;

    m_state->packaged = mf::isPackagedProcess();
    if(!m_state->packaged) {
        const std::wstring executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
        const std::wstring command = L"\"" + executable + L"\" -ToastActivated";
        if(!setRegistryString(kAppKey, L"DisplayName", L"MediaFlyouts") ||
           !setRegistryString(kAppKey, L"CustomActivator", kClassId) ||
           !setRegistryString(kClassKey, nullptr, command))
            return false;
    }

    try {
        CLSID clsid{};
        winrt::check_hresult(CLSIDFromString(kClassId, &clsid));
        winrt::check_hresult(CoRegisterClassObject(clsid, winrt::make<NotificationFactory>().get(),
                                                   CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE | REGCLS_AGILE,
                                                   &m_state->registration));
    } catch(const winrt::hresult_error& e) {
        LOG_ERROR("notifications: COM registration failed (hr={:#x})", static_cast<unsigned long>(e.code()));
        return false;
    }
    m_state->initialized = true;
    LOG_INFO("notifications: initialized (packaged={})", m_state->packaged);
    return true;
}

QString WindowsNotifications::toastXml(const QString& title, const QString& message) {
    QString xml;
    QXmlStreamWriter writer(&xml);
    writer.writeStartElement(QStringLiteral("toast"));
    writer.writeStartElement(QStringLiteral("visual"));
    writer.writeStartElement(QStringLiteral("binding"));
    writer.writeAttribute(QStringLiteral("template"), QStringLiteral("ToastGeneric"));
    writer.writeTextElement(QStringLiteral("text"), title);
    writer.writeTextElement(QStringLiteral("text"), message);
    writer.writeEndElement();
    writer.writeEndElement();
    writer.writeEndElement();
    return xml;
}

bool WindowsNotifications::notify(const QString& title, const QString& message) {
    if(!initialize())
        return false;

    try {
        using namespace winrt::Windows::Data::Xml::Dom;
        using namespace winrt::Windows::UI::Notifications;
        XmlDocument xml;
        xml.LoadXml(winrt::hstring(toastXml(title, message).toStdWString()));
        ToastNotification toast(xml);
        toast.Failed([](const ToastNotification&, const ToastFailedEventArgs& args) {
            LOG_ERROR("notifications: delivery failed (hr={:#x})",
                      static_cast<unsigned long>(args.ErrorCode()));
        });
        auto notifier = m_state->packaged ? ToastNotificationManager::CreateToastNotifier()
                                         : ToastNotificationManager::CreateToastNotifier(kAppId);
        const quint64 id = ++m_state->nextId;
        m_state->active.push_back({id, toast});
        try {
            notifier.Show(toast);
        } catch(const winrt::hresult_error&) {
            m_state->active.pop_back();
            throw;
        }
        QTimer::singleShot(60000, this, [this, id] {
            auto& active = m_state->active;
            active.erase(std::remove_if(active.begin(), active.end(),
                                        [id](const State::ActiveToast& item) { return item.id == id; }),
                         active.end());
        });
        LOG_INFO("notifications: submitted to Windows");
        return true;
    } catch(const winrt::hresult_error& e) {
        LOG_ERROR("notifications: send failed (hr={:#x})", static_cast<unsigned long>(e.code()));
        return false;
    }
}
