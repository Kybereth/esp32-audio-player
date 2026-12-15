#pragma once
#include <cstdio>
#include <memory>

namespace Audio {

    // Stateless deleter forwarding to a C release function, e.g. Deleter<fclose>.
    // Null pointers are never passed to the release function.
    template <auto ReleaseFn> struct Deleter {
        template <class T> void operator()(T* p) const noexcept {
            if (p) ReleaseFn(p);
        }
    };

    // RAII wrapper for stdio FILE*
    using FilePtr = std::unique_ptr<FILE, Deleter<fclose>>;

}  // namespace Audio
