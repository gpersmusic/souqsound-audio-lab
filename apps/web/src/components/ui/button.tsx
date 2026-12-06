import { cva, type VariantProps } from 'class-variance-authority'
import * as React from 'react'
import { cn } from '@/lib/utils'

const buttonVariants = cva(
  'inline-flex items-center justify-center gap-2 rounded-lg text-sm font-medium transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-brand disabled:pointer-events-none disabled:opacity-50 min-h-[40px] px-4',
  {
    variants: {
      variant: {
        primary: 'bg-brand text-ink font-semibold hover:bg-[#6BE8B1]',
        outline: 'border border-ink-500 text-fg hover:bg-ink-700',
        ghost: 'text-fg-muted hover:bg-ink-700 hover:text-fg',
      },
    },
    defaultVariants: { variant: 'primary' },
  },
)

export interface ButtonProps
  extends React.ButtonHTMLAttributes<HTMLButtonElement>,
    VariantProps<typeof buttonVariants> {}

export const Button = React.forwardRef<HTMLButtonElement, ButtonProps>(({ className, variant, ...props }, ref) => (
  <button ref={ref} className={cn(buttonVariants({ variant }), className)} {...props} />
))
Button.displayName = 'Button'
