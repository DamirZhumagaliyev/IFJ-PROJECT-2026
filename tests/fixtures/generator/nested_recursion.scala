import ifj26.*
def fib(n:Int):Int=
  if n<=1 then
    return n
  return fib(n-1)+fib(n-2)

@main def run(): Unit =
  print(fib(10))
