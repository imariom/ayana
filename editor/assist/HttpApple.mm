// HTTP on macOS: NSURLSession (D-197). Built with ARC.

#include "HttpBackend.h"

#import <Foundation/Foundation.h>

#include <string>

using ayana::editor::assist::HttpHeaders;
using ayana::editor::assist::detail::HttpSink;

@interface AyanaHttpDelegate : NSObject <NSURLSessionDataDelegate>
- (instancetype)initWithSink:(HttpSink*)sink;
@property(nonatomic, readonly) dispatch_semaphore_t done;
@property(nonatomic, strong) NSError* error;
@property(nonatomic) BOOL headSent;
- (void)sendHead:(NSURLResponse*)response;
@end

@implementation AyanaHttpDelegate {
    HttpSink* _sink;
}

- (instancetype)initWithSink:(HttpSink*)sink {
    if ((self = [super init])) {
        _sink = sink;
        _done = dispatch_semaphore_create(0);
    }
    return self;
}

- (void)sendHead:(NSURLResponse*)response {
    if (self.headSent) return;
    self.headSent = YES;
    int status = 0;
    __block HttpHeaders headers;
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse* http = (NSHTTPURLResponse*)response;
        status = static_cast<int>(http.statusCode);
        [http.allHeaderFields enumerateKeysAndObjectsUsingBlock:^(id key, id value, BOOL*) {
            headers.emplace_back([[key description] UTF8String], [[value description] UTF8String]);
        }];
    }
    _sink->head(status, std::move(headers));
}

- (void)URLSession:(NSURLSession*)session
              dataTask:(NSURLSessionDataTask*)task
    didReceiveResponse:(NSURLResponse*)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    (void)session;
    (void)task;
    [self sendHead:response];
    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
    (void)session;
    (void)task;
    [data enumerateByteRangesUsingBlock:^(const void* bytes, NSRange range, BOOL*) {
        _sink->data(std::string_view(static_cast<const char*>(bytes), range.length));
    }];
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    (void)session;
    if (!error && task.response) [self sendHead:task.response];
    self.error = error;
    dispatch_semaphore_signal(_done);
}

@end

namespace ayana::editor::assist::detail {

const char* backendName() { return "NSURLSession"; }

std::string perform(const HttpRequest& request, HttpSink& sink) {
    @autoreleasepool {
        NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:request.url.c_str()]];
        if (!url) return "The address isn't valid: " + request.url;

        NSURLSessionConfiguration* config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        config.timeoutIntervalForRequest = request.idleTimeoutSeconds;  // between two pieces of data
        config.timeoutIntervalForResource = 60 * 60;                    // a whole reply
        config.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        config.URLCache = nil;
        config.HTTPCookieStorage = nil;

        NSOperationQueue* queue = [[NSOperationQueue alloc] init];
        queue.maxConcurrentOperationCount = 1; // the delegate's calls come in order
        AyanaHttpDelegate* delegate = [[AyanaHttpDelegate alloc] initWithSink:&sink];
        NSURLSession* session = [NSURLSession sessionWithConfiguration:config delegate:delegate delegateQueue:queue];

        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url];
        req.HTTPMethod = [NSString stringWithUTF8String:request.method.c_str()];
        for (const auto& [name, value] : request.headers)
            [req setValue:[NSString stringWithUTF8String:value.c_str()]
                forHTTPHeaderField:[NSString stringWithUTF8String:name.c_str()]];
        if (!request.body.empty()) req.HTTPBody = [NSData dataWithBytes:request.body.data() length:request.body.size()];

        NSURLSessionDataTask* task = [session dataTaskWithRequest:req];
        sink.setAbort([task] { [task cancel]; });
        if (sink.cancelled()) [task cancel];
        [task resume];
        dispatch_semaphore_wait(delegate.done, DISPATCH_TIME_FOREVER);
        sink.setAbort({});
        [session invalidateAndCancel]; // the session holds its delegate until it's invalidated

        NSError* error = delegate.error;
        if (!error || sink.cancelled()) return {};
        if ([error.domain isEqualToString:NSURLErrorDomain]) {
            switch (error.code) {
            case NSURLErrorTimedOut: return "The connection timed out.";
            case NSURLErrorCannotFindHost:
            case NSURLErrorCannotConnectToHost:
            case NSURLErrorDNSLookupFailed: return "Couldn't connect to " + (url.host ? std::string(url.host.UTF8String) : std::string("the server")) + ".";
            case NSURLErrorNotConnectedToInternet: return "This computer isn't connected to the internet.";
            case NSURLErrorNetworkConnectionLost: return "The connection closed before the reply was complete.";
            default: break;
            }
        }
        return error.localizedDescription ? std::string(error.localizedDescription.UTF8String) : "The request failed.";
    }
}

} // namespace ayana::editor::assist::detail
