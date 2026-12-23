def fibonacci(count):
    a, b = 0, 1
    for index in range(count):
        print(a)
        a, b = b, a + b


fibonacci(10)
