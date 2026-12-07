#pragma once

#include "targetver.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <Ole2.h>
#include <OleCtl.h>
#include <inputscope.h>
#include <msctf.h>
#include <assert.h>

#include <chrono>
#include <deque>
#include <iomanip>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(__has_include) && __has_include(<atlcomcli.h>)
#include <atlcomcli.h>
#else
template <typename T>
class CComPtr {
 public:
  CComPtr() noexcept : p(nullptr) {}
  CComPtr(T* lp) noexcept : p(lp) {
    if (p)
      p->AddRef();
  }
  CComPtr(const CComPtr<T>& other) noexcept : p(other.p) {
    if (p)
      p->AddRef();
  }
  CComPtr(CComPtr<T>&& other) noexcept : p(other.p) { other.p = nullptr; }
  ~CComPtr() { Release(); }

  void Release() noexcept {
    if (p) {
      T* tmp = p;
      p = nullptr;
      tmp->Release();
    }
  }

  void Attach(T* lp) noexcept {
    if (p)
      p->Release();
    p = lp;
  }

  T* Detach() noexcept {
    T* tmp = p;
    p = nullptr;
    return tmp;
  }

  CComPtr<T>& operator=(T* lp) noexcept {
    if (p != lp) {
      if (lp)
        lp->AddRef();
      if (p)
        p->Release();
      p = lp;
    }
    return *this;
  }

  CComPtr<T>& operator=(const CComPtr<T>& other) noexcept {
    return (*this = other.p);
  }

  CComPtr<T>& operator=(CComPtr<T>&& other) noexcept {
    if (this != &other) {
      Release();
      p = other.p;
      other.p = nullptr;
    }
    return *this;
  }

  operator T*() const noexcept { return p; }
  T* operator->() const noexcept { return p; }
  T** operator&() noexcept {
    Release();
    return &p;
  }

  HRESULT CoCreateInstance(REFCLSID rclsid,
                           LPUNKNOWN pUnkOuter = nullptr,
                           DWORD dwClsContext = CLSCTX_ALL) noexcept {
    Release();
    return ::CoCreateInstance(rclsid, pUnkOuter, dwClsContext, __uuidof(T),
                              reinterpret_cast<void**>(&p));
  }

  T* p;
};
#endif

template <typename I>
using com_ptr = CComPtr<I>;
