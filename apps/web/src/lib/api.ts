'use client'
import { createClient } from './supabase/client'

export const API = process.env.NEXT_PUBLIC_API_URL ?? 'http://localhost:8000'

export class ApiError extends Error {
  constructor(public status: number, public code: string, message: string) {
    super(message)
  }
}

async function token(): Promise<string> {
  const { data } = await createClient().auth.getSession()
  const t = data.session?.access_token
  if (!t) throw new ApiError(401, 'unauthorized', 'Please sign in again.')
  return t
}

export async function api<T>(path: string, init: RequestInit = {}): Promise<T> {
  let res: Response
  try {
    res = await fetch(`${API}${path}`, {
      ...init,
      headers: {
        'Content-Type': 'application/json',
        Authorization: `Bearer ${await token()}`,
        ...(init.headers ?? {}),
      },
    })
  } catch (e) {
    if (e instanceof ApiError) throw e
    throw new ApiError(0, 'network', `Cannot reach the Audio Lab API at ${API}. Is it running?`)
  }
  const body = await res.json().catch(() => null)
  if (!res.ok) {
    const err = body?.error ?? {}
    throw new ApiError(res.status, err.code ?? 'error', err.message ?? `Request failed (${res.status})`)
  }
  return body as T
}

/** PUT a file to a presigned URL with upload progress (fetch has no upload progress). */
export function putWithProgress(
  url: string,
  file: File,
  headers: Record<string, string>,
  onProgress: (fraction: number) => void,
): Promise<void> {
  return new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest()
    xhr.open('PUT', url)
    Object.entries(headers).forEach(([k, v]) => xhr.setRequestHeader(k, v))
    xhr.upload.onprogress = (e) => e.lengthComputable && onProgress(e.loaded / e.total)
    xhr.onload = () =>
      xhr.status >= 200 && xhr.status < 300
        ? resolve()
        : reject(new ApiError(xhr.status, 'upload_failed', `Upload failed (${xhr.status})`))
    xhr.onerror = () => reject(new ApiError(0, 'network', 'Upload failed: network error'))
    xhr.send(file)
  })
}

/** Downloads an authenticated API response as a file (a plain link cannot carry the token). */
export async function downloadFromApi(path: string, fallbackName: string): Promise<void> {
  const res = await fetch(`${API}${path}`, { headers: { Authorization: `Bearer ${await token()}` } })
  if (!res.ok) {
    const err = (await res.json().catch(() => null))?.error ?? {}
    throw new ApiError(res.status, err.code ?? 'error', err.message ?? `Download failed (${res.status})`)
  }
  const name = /filename="([^"]+)"/.exec(res.headers.get('content-disposition') ?? '')?.[1] ?? fallbackName
  const url = URL.createObjectURL(await res.blob())
  const a = document.createElement('a')
  a.href = url
  a.download = name
  document.body.appendChild(a)
  a.click()
  a.remove()
  setTimeout(() => URL.revokeObjectURL(url), 10_000)
}
