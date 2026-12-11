#ifdef __APPLE__
#import "Photino.Mac.NavigationDelegate.h"

@implementation NavigationDelegate : NSObject

    - (void)webView:(WKWebView *)webView 
        didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge
        completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition disposition, NSURLCredential *credential))completionHandler {
            bool ignoreCertificateErrorsEnabled = false;
            photino->GetIgnoreCertificateErrorsEnabled(&ignoreCertificateErrorsEnabled);
            if (ignoreCertificateErrorsEnabled && challenge.protectionSpace.serverTrust != nil
                && [challenge.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust])
            {
                SecTrustRef serverTrust = challenge.protectionSpace.serverTrust;
                completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:serverTrust]);
            }
            else
            {
                completionHandler(NSURLSessionAuthChallengePerformDefaultHandling, nil);
            }
        }

@end
#endif