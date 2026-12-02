// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/ActorFunctor>
#include <Mib/Encoding/EJson>

namespace NMib::NWeb
{
	struct CHttpClientActor : public NConcurrency::CActor
	{
		struct CState;

		struct CCertificateConfig
		{
			NContainer::CByteVector m_ClientCertificate;
			NContainer::CSecureByteVector m_ClientKey;
			NContainer::CByteVector m_CertificateAuthorities;
		};

		enum EMethod : uint8
		{
			EMethod_GET
			, EMethod_HEAD
			, EMethod_POST
			, EMethod_PATCH
			, EMethod_PUT
			, EMethod_DELETE
		};

		struct CAsyncReadData
		{
			int64 m_Size = -1;
			NConcurrency::TCActorFunctor<NConcurrency::TCFuture<NContainer::CByteVector> (umint _nBytes)> m_fRead;
		};

		struct CAsyncWriteData
		{
			NConcurrency::TCActorFunctor<NConcurrency::TCFuture<void> (NContainer::CByteVector _Data)> m_fWrite;
		};

		struct CRequest
		{
			CAsyncReadData &f_AsyncSend();
			CAsyncWriteData &f_AsyncReceive();

			NStr::CStr m_URL;

			NContainer::TCMap<NStr::CStr, NStr::CStr, NStr::CCompareNoCase> m_Headers;
			NContainer::TCMap<NStr::CStr, NStr::CStr> m_Cookies;

			NStorage::TCVariant<void, NContainer::CByteVector, CAsyncReadData> m_SendData;
			NStorage::TCVariant<void, CAsyncWriteData> m_ReceiveData;

			EMethod m_Method = EMethod_GET;
			bool m_bFollowRedirects = false;
			bool m_bSetDefaultHeaders = true;
			umint m_MaxBodySize = 0; // Bytes of a body that isn't streamed to m_ReceiveData, 0 for all; a longer one ends the transfer and sets m_bBodyTruncated
		};

		struct CResult
		{
			CResult() = default;
			CResult(CState const &_State);

			NEncoding::CEJsonSorted f_ToJson() const;

			NStr::CStr m_StatusMessage;
			NContainer::TCMap<NStr::CStr, NStr::CStr, NStr::CCompareNoCase> m_Headers;
			NStr::CStr m_Body;
			uint32 m_StatusCode = 0;
			bool m_bBodyTruncated = false;
		};

		using CRequestData = NStorage::TCVariant<NContainer::CByteVector, NStr::CStr, NEncoding::CEJsonSorted, NEncoding::CEJsonOrdered, NEncoding::CJsonSorted, NEncoding::CJsonOrdered>;

		CHttpClientActor(CCertificateConfig const &_CertificateConfig = {}, fp64 _StallTimeout = 0.0);
		~CHttpClientActor();

		NConcurrency::TCFuture<CResult> f_Get(NStr::CStr _URL, NContainer::TCMap<NStr::CStr, NStr::CStr> _Headers);

		NConcurrency::TCFuture<CResult> f_Head(NStr::CStr _URL, NContainer::TCMap<NStr::CStr, NStr::CStr> _Headers);

		NConcurrency::TCFuture<CResult> f_Post(NStr::CStr _URL, NContainer::TCMap<NStr::CStr, NStr::CStr> _Headers, CRequestData _Data);

		NConcurrency::TCFuture<CResult> f_Patch(NStr::CStr _URL, NContainer::TCMap<NStr::CStr, NStr::CStr> _Headers, CRequestData _Data);

		NConcurrency::TCFuture<CResult> f_Put(NStr::CStr _URL, NContainer::TCMap<NStr::CStr, NStr::CStr> _Headers, CRequestData _Data);

		NConcurrency::TCFuture<CResult> f_Delete(NStr::CStr _URL, NContainer::TCMap<NStr::CStr, NStr::CStr> _Headers);

		NConcurrency::TCFuture<CResult> f_SendRequest(CRequest _Request);

		static constexpr NConcurrency::EPriority mc_Priority = NConcurrency::EPriority_NormalHighCPU;

	private:
		struct CInternal;

		void fp_Construct() override;
		NConcurrency::TCFuture<void> fp_Destroy() override;

		void fp_Drive(smint _Socket, int _Events);
		void fp_Fail(NException::CExceptionPointer &&_pError);
		void fp_SocketReady(smint _Socket, uint64 _Generation, NSys::EIoLoopEvent _Events, int _Error);
		NConcurrency::TCFuture<void> fp_SetTimer(uint64 _Generation, long _Milliseconds);
		NConcurrency::TCFuture<void> fp_PrepareCertificates();
		NConcurrency::TCFuture<void> fp_RequestFinished(NStr::CStr _RequestID, int32 _ResultCode, NException::CExceptionPointer _pException);

		NStorage::TCUniquePointer<CInternal> mp_pInternal;
	};

	struct CHttpClientRequestExceptionData
	{
		template <typename tf_CStream>
		void f_Stream(tf_CStream &_Stream);

		static CHttpClientRequestExceptionData fs_FromResult(CHttpClientActor::CResult const &_Result);

		uint32 m_StatusCode = 0;
		NStr::CStr m_StatusMessage;
	};

	DMibImpErrorSpecificClassDefine(CHttpClientRequestException, NMib::NException::CException, CHttpClientRequestExceptionData);

#define DMibErrorWebRequest(d_Description, d_Specific) DMibImpErrorSpecific(NMib::NWeb::CHttpClientRequestException, d_Description, d_Specific)
#define DMibErrorInstanceWebRequest(d_Description, d_Specific) DMibImpExceptionInstanceSpecific(NMib::NWeb::CHttpClientRequestException, d_Description, d_Specific)
}

#ifndef DMibPNoShortCuts
using namespace NMib::NWeb;
#endif

#include "Malterlib_Web_HttpClient.hpp"
