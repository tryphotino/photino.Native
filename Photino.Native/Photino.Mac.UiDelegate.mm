#ifdef __APPLE__
#import "Photino.Mac.UiDelegate.h"

static NSString *MessageOrigin(WKScriptMessage *message)
{
    WKFrameInfo *frame = message.frameInfo;
    WKSecurityOrigin *origin = frame.securityOrigin;
    NSURLComponents *source = nil;
    if (frame.isMainFrame && origin.protocol.length && origin.host.length) {
        source = [[[NSURLComponents alloc] init] autorelease];
        source.scheme = origin.protocol;
        source.host = origin.host;
        if (origin.port > 0) source.port = @(origin.port);
    }
    return source.string;
}

@implementation UiDelegate : NSObject
- (void)userContentController:(WKUserContentController *)userContentController
        didReceiveScriptMessage:(WKScriptMessage *)message
{
    if (![message.body isKindOfClass:[NSString class]]) return;
    char *messageUtf8 = (char *)[message.body UTF8String];
    DeliverWebMessage(webMessageReceivedCallback, messageUtf8, MessageOrigin(message).UTF8String);
}

- (void)userContentController:(WKUserContentController *)controller
      didReceiveScriptMessage:(WKScriptMessage *)message
                 replyHandler:(void (^)(id, NSString *))reply
{
    if (![message.body isKindOfClass:[NSString class]]) {
        reply(nil, @"Invalid call");
        return;
    }
    auto result = photino->CallWebObject(MessageOrigin(message).UTF8String, [message.body UTF8String]);
    reply([NSString stringWithUTF8String:result.c_str()], nil);
}

- (void)webView:(WKWebView *)webView
        runJavaScriptAlertPanelWithMessage:(NSString *)message
        initiatedByFrame:(WKFrameInfo *)frame
        completionHandler:(void (^)(void))completionHandler
{
    ScriptReply reply;
    if (photino && photino->RequestInput(ScriptKind::Alert, message.UTF8String, nullptr, reply)) {
        completionHandler();
        return;
    }
    NSAlert* alert = [[NSAlert alloc] init];

    [alert setMessageText: @"Alert"];
    [alert setInformativeText:message];
    [alert addButtonWithTitle:@"OK"];

    [alert beginSheetModalForWindow:window completionHandler:^void (NSModalResponse response) {
        completionHandler();
        [alert release];
    }];
}

- (void)webView:(WKWebView *)webView
        runJavaScriptConfirmPanelWithMessage:(NSString *)message
        initiatedByFrame:(WKFrameInfo *)frame
        completionHandler:(void (^)(BOOL result))completionHandler
{
    ScriptReply reply;
    if (photino && photino->RequestInput(ScriptKind::Confirm, message.UTF8String, nullptr, reply)) {
        completionHandler(reply.answer == ScriptAnswer::Accept);
        return;
    }
    NSAlert* alert = [[NSAlert alloc] init];

    [alert setMessageText: @"Confirm"];
    [alert setInformativeText:message];
    
    [alert addButtonWithTitle:@"OK"];
    [alert addButtonWithTitle:@"Cancel"];

    [alert beginSheetModalForWindow:window completionHandler:^void (NSModalResponse response) {
        completionHandler(response == NSAlertFirstButtonReturn);
        [alert release];
    }];
}

- (void)webView:(WKWebView *)webView
        runJavaScriptTextInputPanelWithPrompt:(NSString *)prompt
        defaultText:(NSString *)defaultText
        initiatedByFrame:(WKFrameInfo *)frame
        completionHandler:(void (^)(NSString *result))completionHandler
{
    ScriptReply reply;
    if (photino && photino->RequestInput(ScriptKind::Prompt, prompt.UTF8String, defaultText.UTF8String, reply)) {
        completionHandler(reply.answer == ScriptAnswer::Accept ? [NSString stringWithUTF8String:reply.text ?: ""] : nil);
        return;
    }
    NSAlert* alert = [[NSAlert alloc] init];

    [alert setMessageText: @"Prompt"];
    [alert setInformativeText:prompt];
    
    [alert addButtonWithTitle:@"OK"];
    [alert addButtonWithTitle:@"Cancel"];
    
    NSTextField* input = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 200, 24)];
    [input setStringValue:defaultText ?: @""];
    [alert setAccessoryView:input];
    [input release];
    
    [alert beginSheetModalForWindow:window completionHandler:^void (NSModalResponse response) {
        [input validateEditing];
        completionHandler(response == NSAlertFirstButtonReturn ? [input stringValue] : nil);
        [alert release];
    }];
}

- (void)webView:(WKWebView *)webView 
        runOpenPanelWithParameters:(WKOpenPanelParameters *)parameters 
        initiatedByFrame:(WKFrameInfo *)frame 
        completionHandler:(void (^)(NSArray<NSURL *> *URLs))completionHandler
{
    NSOpenPanel* openDlg = [NSOpenPanel openPanel];
    [openDlg setCanChooseFiles:![parameters allowsDirectories]];
    [openDlg setCanChooseDirectories:[parameters allowsDirectories]];
    openDlg.allowsMultipleSelection = [parameters allowsMultipleSelection];
    [openDlg setPrompt:NSLocalizedString(@"OK", nil)];

    [openDlg beginSheetModalForWindow:window completionHandler:^void (NSModalResponse response) {
        completionHandler(response == NSModalResponseOK ? [openDlg URLs] : nil);
    }];
}

- (void)webView:(WKWebView *)webView 
        requestMediaCapturePermissionForOrigin:(WKSecurityOrigin *)origin 
        initiatedByFrame:(WKFrameInfo *)frame 
        type:(WKMediaCaptureType)type 
        decisionHandler:(void (^)(WKPermissionDecision decision))decisionHandler
{
    bool grantPermissions;
    photino->GetGrantBrowserPermissions(&grantPermissions);
    decisionHandler(grantPermissions ? WKPermissionDecisionGrant : WKPermissionDecisionPrompt);
}
@end

#endif
