import ifj26.*
def f():Unit=
  print("x")

@main def run(): Unit =
  print(f())
  print(f().toString)
  print(s"${f()}")
