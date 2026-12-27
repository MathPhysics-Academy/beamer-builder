// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Sets the language of macOS's own windows (open, save, choose a folder)
// when the app's language setting differs from the system's.
//
// The value goes in the argument domain, as if the app were started with
// `-AppleLanguages (de)`, so it lasts for this run and nothing is written to
// the app's preferences. It must be set before NSApplication starts, because
// AppKit fixes its language the first time it looks up a word.
#import <Foundation/Foundation.h>

#include "mac_language.h"

void deck_prefer_mac_language(const char* locale) {
  @autoreleasepool {
    // Apple writes pt-BR where Qt and the settings write pt_BR.
    NSString* name = [[NSString stringWithUTF8String:locale] stringByReplacingOccurrencesOfString:@"_"
                                                                                       withString:@"-"];
    if (name.length == 0) return;
    NSUserDefaults* defaults = [NSUserDefaults standardUserDefaults];
    // Kept: what the command line already put there.
    NSMutableDictionary* arguments = [[defaults volatileDomainForName:NSArgumentDomain] mutableCopy];
    if (arguments == nil) arguments = [NSMutableDictionary dictionary];
    if (arguments[@"AppleLanguages"] != nil) return;
    arguments[@"AppleLanguages"] = @[ name ];
    [defaults setVolatileDomain:arguments forName:NSArgumentDomain];
  }
}
