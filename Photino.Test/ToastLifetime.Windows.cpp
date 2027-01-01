// Developer command prompt: cl /EHsc /std:c++17 Photino.Test\ToastLifetime.Windows.cpp ole32.lib shell32.lib propsys.lib runtimeobject.lib
// Drive the actual WinRT callbacks without creating shortcuts or showing notifications.
#undef NDEBUG
#include "../Photino.Native/Dependencies/wintoastlib.cpp"
#include <thread>

using Activated = ITypedEventHandler<ToastNotification*, IInspectable*>;
using Dismissed = ITypedEventHandler<ToastNotification*, ToastDismissedEventArgs*>;
using Failed = ITypedEventHandler<ToastNotification*, ToastFailedEventArgs*>;

class TestToast final : public RuntimeClass<RuntimeClassFlags<WinRtClassicComMix>, IToastNotification>
{
public:
    ComPtr<Activated> activated;
    ComPtr<Dismissed> dismissed;
    ComPtr<Failed> failed;
    HRESULT STDMETHODCALLTYPE add_Activated(Activated* h, EventRegistrationToken*) override { activated = h; return S_OK; }
    HRESULT STDMETHODCALLTYPE add_Dismissed(Dismissed* h, EventRegistrationToken*) override { dismissed = h; return S_OK; }
    HRESULT STDMETHODCALLTYPE add_Failed(Failed* h, EventRegistrationToken*) override { failed = h; return S_OK; }
    HRESULT STDMETHODCALLTYPE remove_Activated(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_Dismissed(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_Failed(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_Content(IXmlDocument**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_ExpirationTime(IReference<DateTime>*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_ExpirationTime(IReference<DateTime>**) override { return E_NOTIMPL; }
};

class Activation final : public RuntimeClass<RuntimeClassFlags<WinRtClassicComMix>, IToastActivatedEventArgs>
{
public:
    HRESULT STDMETHODCALLTYPE get_Arguments(HSTRING* value) override { return WindowsCreateString(L"42", 2, value); }
};

struct Handler final : IWinToastHandler
{
    mutable int action = -1;
    void toastActivated() const override {}
    void toastActivated(int index) const override { action = index; }
    void toastDismissed(WinToastDismissalReason) const override {}
    void toastFailed() const override {}
};

int main()
{
    auto buffer = std::make_shared<ToastBuffer>();
    assert(WinToast::isCompatible());
    auto activation = Make<Activation>();
    auto handlerWithAction = std::make_shared<Handler>();
    auto actionable = Make<TestToast>();
    assert(SUCCEEDED(Util::setEventHandlers(actionable.Get(), handlerWithAction, 0, buffer, 1)));
    assert(buffer->add(1, actionable));
    actionable->activated->Invoke(actionable.Get(), activation.Get());
    assert(handlerWithAction->action == 42);
    assert(activation.Detach()->Release() == 0);
    assert(buffer->drain().empty());

    for (int id = 0; id < 10000; ++id)
    {
        auto toast = Make<TestToast>();
        auto handler = std::make_shared<Handler>();
        std::weak_ptr<Handler> observer = handler;
        assert(SUCCEEDED(Util::setEventHandlers(toast.Get(), handler, 0, buffer, id)));
        assert(buffer->add(id, toast));
        handler.reset();
        assert(!observer.expired());
        switch (id % 3)
        {
        case 0: toast->activated->Invoke(toast.Get(), nullptr); break;
        case 1: toast->dismissed->Invoke(toast.Get(), nullptr); break;
        case 2: toast->failed->Invoke(toast.Get(), nullptr); break;
        }
        toast.Reset();
        assert(observer.expired());
    }
    assert(buffer->drain().empty());

    auto old = Make<TestToast>();
    auto next = Make<TestToast>();
    assert(SUCCEEDED(Util::setEventHandlers(old.Get(), std::make_shared<Handler>(), 0, buffer, 7)));
    assert(buffer->add(7, old));
    assert(buffer->take(7).Get() == old.Get());
    assert(buffer->add(7, next));
    old->failed->Invoke(old.Get(), nullptr);
    assert(buffer->take(7).Get() == next.Get());

    assert(buffer->add(7, old));
    std::thread completion([&] { old->dismissed->Invoke(old.Get(), nullptr); });
    buffer->drain();
    completion.join();
    assert(buffer->drain().empty());
    buffer.reset();
    old->failed->Invoke(old.Get(), nullptr);
}
