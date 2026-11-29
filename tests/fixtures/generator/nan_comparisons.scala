import ifj26.*
@main def run():Unit=
  val a=1e308*1e308
  val n=a-a
  print(n<=1.0)
  print(n>=1.0)
  print(n==n)
  print(n!=n)
  print(n.toInt)
